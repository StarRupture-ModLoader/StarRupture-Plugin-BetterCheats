#include "player_movement.h"
#include "Chimera_classes.hpp"
#include "movement_fields.h"
#include "game_undo.h"
#include "shared_record.h"
#include "handover_plugin.h"
#include "handover_runtime.h"
#include "stock_pair.h"
#include "map_field_macros.h"
#include "player_fields.h"
#include "plugin_log.h"
#include "plugin_presets.h"
#include "module_host.h"
#include "module_setup.h"
#include "movement_import.h"
#include "session_store.h"
#include "keybind_picker.h"
#include "ui_widgets.h"
#include "attribute_compose.h"
#include "cheat_math.h"
#include "player_lookup.h"
#include "game_thread.h"
#include "object_ref.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>

// No-clip is the classic UE ghost cheat, done entirely through the generated
// SDK — no AOB patterns, no detours:
//
//   * the capsule stops colliding, so nothing blocks the character
//   * the movement mode becomes MOVE_Flying, which skips gravity and the floor
//     checks that would otherwise drop the character out of the world
//   * bCheatFlying tells the movement component this flying is deliberate, so a
//     listen host does not correct it back
//
// Horizontal movement still comes from the game's own input; the game only
// steers on the horizontal plane, so Space / Left Ctrl are fed in here as an
// extra vertical axis.
//
// Everything that touches a UObject runs on the game thread (Tick).
// RenderImGui() runs on the render thread and only ever reads the snapshot.

namespace BetterCheats::Panels::Movement
{
	namespace
	{
		// The host the module was given in Init, null before and after. Keybind
		// callbacks and the render thread read it into a local first, because a
		// reload can end it between two reads.
		std::atomic<ModuleHost*> g_host{ nullptr };

		// Movement's own values and saved presets: <Plugins>\BestMovement\<session>.json and
		// <Plugins>\config\BestMovement-Presets.ini. Before Init the store holds nothing and writes nothing.
		SessionStore         g_store{ "BestMovement" };
		uint32_t             g_syncedGeneration = 0; // the host generation last followed; game thread only
		PluginPresets::Store g_presets([](const char* msg) { LOG_WARN("%s", msg); });

		SessionStore& Session()
		{
			return g_store;
		}

		// Game thread. Follows the host to the session it has loaded.
		void SyncSession(ModuleHost& host)
		{
			ModuleSetup::SyncSession(host, g_store, g_syncedGeneration, &MovementImport::ImportSession);
		}

		constexpr float kDefaultFlySpeedMultiplier = 3.0f;
		constexpr float kMinFlySpeedMultiplier     = 1.0f;
		constexpr float kMaxFlySpeedMultiplier     = 25.0f;

		// Used only if the movement component ships with no fly speed of its own —
		// UCharacterMovementComponent's own default, in cm/s.
		constexpr float kFallbackMaxFlySpeed = 600.0f;

		// ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp
		constexpr int kTableFlags = (1 << 6) | (1 << 9) | (3 << 13);

		// A value is applied only when it differs from the game default, so there is
		// no separate enable toggle to keep in sync -- resetting a row IS disabling
		// it. See cheat_math.h for kActiveEpsilon/DiffersFromDefault, shared with
		// player_weapons.cpp.

		// MaxEnergy.CurrentValue is an absolute stamina-pool size, not a multiplier,
		// so its composed result gets a generous sanity clamp instead of reusing
		// kRaws[kRawMaxEnergy]'s 0.10x-20.0x range -- that range bounds the slider
		// (the multiplier), not the pool size it produces.
		constexpr float kMaxEnergyFloor   = 1.0f;
		constexpr float kMaxEnergyCeiling = 1000000.0f;

		// Wanted state — written from the render thread and the keybind callback,
		// read on the game thread.
		std::atomic<bool>  g_noClipWanted{ false };
		std::atomic<float> g_flySpeedMultiplier{ kDefaultFlySpeedMultiplier };

		// Flight and wall-clipping are separate concerns. F9 toggles FLIGHT; this
		// decides whether the capsule also stops colliding while flying. Off gives you
		// flight that still bumps into the world, which is what you want for getting
		// around a base without falling through it.
		std::atomic<bool> g_passThroughWalls{ true };

		// Applied state — game thread only. The altered character can stop being
		// the local pawn and come back, so its state and saved values are kept
		// while it is alive. Another character as the local pawn drops them.
		bool                                   g_active = false;
		ObjectRef<SDK::ACrCharacterPlayerBase> g_altered;
		SDK::FName                             g_alteredName{};

		SDK::ECollisionEnabled g_savedCollision     = SDK::ECollisionEnabled::QueryAndPhysics;
		float                  g_savedMaxFlySpeed   = kFallbackMaxFlySpeed;
		float                  g_savedFlyingBraking = 0.0f;
		bool                   g_savedCheatFlying   = false;

		// Key state is polled rather than bound: the modloader exposes press and
		// release events, not "is held", and holding Space is exactly what
		// ascending needs. Only listen while this process owns the foreground
		// window, or the character climbs while the player is in another app.
		bool IsGameForeground()
		{
			HWND foreground = GetForegroundWindow();
			if (!foreground) return false;

			DWORD pid = 0;
			GetWindowThreadProcessId(foreground, &pid);
			return pid == GetCurrentProcessId();
		}

		bool IsKeyHeld(int virtualKey)
		{
			return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
		}

		// The altered character, or null once it is gone. The name tells apart a
		// later character that got the same slot and address.
		SDK::ACrCharacterPlayerBase* AlteredCharacter()
		{
			SDK::ACrCharacterPlayerBase* character = g_altered.Get();
			return character && character->Name == g_alteredName ? character : nullptr;
		}

		void ForgetAltered()
		{
			g_active = false;
			g_altered.Reset();
		}

		void Enable(SDK::ACrCharacterPlayerBase* character)
		{
			SDK::UCharacterMovementComponent* move    = character->CharacterMovement;
			SDK::UCapsuleComponent*           capsule = character->CapsuleComponent;
			if (!move || !capsule) return;

			g_savedCollision     = capsule->GetCollisionEnabled();
			g_savedMaxFlySpeed   = move->MaxFlySpeed > 0.0f ? move->MaxFlySpeed : kFallbackMaxFlySpeed;
			g_savedFlyingBraking = move->BrakingDecelerationFlying;
			g_savedCheatFlying   = move->bCheatFlying != 0;

			if (g_passThroughWalls.load()) capsule->SetCollisionEnabled(SDK::ECollisionEnabled::NoCollision);
			move->bCheatFlying = 1;
			move->SetMovementMode(SDK::EMovementMode::MOVE_Flying, 0);

			g_active      = true;
			g_alteredName = character->Name;
			g_altered.Set(character);

			LOG_INFO("Movement: no-clip enabled.");
		}

		void Disable(SDK::ACrCharacterPlayerBase* character)
		{
			ForgetAltered();

			SDK::UCharacterMovementComponent* move    = character->CharacterMovement;
			SDK::UCapsuleComponent*           capsule = character->CapsuleComponent;

			if (capsule) capsule->SetCollisionEnabled(g_savedCollision);

			if (move)
			{
				move->MaxFlySpeed               = g_savedMaxFlySpeed;
				move->BrakingDecelerationFlying = g_savedFlyingBraking;
				move->bCheatFlying              = g_savedCheatFlying ? 1 : 0;

				// Falling rather than walking: the character is usually in mid-air
				// when no-clip goes off, and the engine drops it into walking as
				// soon as it finds a floor.
				move->SetMovementMode(SDK::EMovementMode::MOVE_Falling, 0);
			}

			LOG_INFO("Movement: no-clip disabled.");
		}

		void MaintainNoClip(SDK::ACrCharacterPlayerBase* character, float multiplier)
		{
			SDK::UCharacterMovementComponent* move = character->CharacterMovement;
			if (!move) return;

			move->bCheatFlying = 1;

			// Zipline, slide and dash all drive the movement mode themselves, so
			// take it back whenever something else has changed it.
			if (move->MovementMode != SDK::EMovementMode::MOVE_Flying) move->SetMovementMode(SDK::EMovementMode::MOVE_Flying, 0);

			// Honour a mid-flight change to the wall-clipping toggle rather than making
			// the player land and take off again.
			if (SDK::UCapsuleComponent* capsule = character->CapsuleComponent)
			{
				const bool wantGhost = g_passThroughWalls.load();
				const bool isGhost   = capsule->GetCollisionEnabled() == SDK::ECollisionEnabled::NoCollision;
				if (wantGhost && !isGhost)
					capsule->SetCollisionEnabled(SDK::ECollisionEnabled::NoCollision);
				else if (!wantGhost && isGhost)
					capsule->SetCollisionEnabled(g_savedCollision);
			}

			const float maxSpeed = g_savedMaxFlySpeed * multiplier;
			move->MaxFlySpeed    = maxSpeed;

			// Flying braking ships at 0 on most components, which means coasting
			// forever once you let go. Brake hard instead so the character parks
			// where the player stopped steering.
			move->BrakingDecelerationFlying = maxSpeed * 4.0f;

			ModuleHost* host = g_host.load();
			if ((host && host->IsMenuOpen()) || !IsGameForeground()) return;

			float vertical = 0.0f;
			if (IsKeyHeld(VK_SPACE)) vertical += 1.0f;
			if (IsKeyHeld(VK_LCONTROL) || IsKeyHeld(VK_RCONTROL)) vertical -= 1.0f;

			if (vertical != 0.0f) character->AddMovementInput(SDK::FVector(0.0, 0.0, 1.0), vertical, true);
		}

		// Snapshot — populated on the game thread (Tick), read on the ImGui render
		// thread. Never touch SDK objects from RenderImGui().
		struct MovementSnapshot
		{
			bool  characterFound = false;
			bool  active         = false;
			float baseFlySpeed   = kFallbackMaxFlySpeed;
		};

		std::mutex       g_snapshotMutex;
		MovementSnapshot g_snapshot;

		void RefreshSnapshot(SDK::ACrCharacterPlayerBase* character)
		{
			MovementSnapshot snap;
			snap.characterFound = character != nullptr;
			snap.active         = g_active;
			snap.baseFlySpeed   = g_active ? g_savedMaxFlySpeed : kFallbackMaxFlySpeed;

			if (!g_active && character && character->CharacterMovement && character->CharacterMovement->MaxFlySpeed > 0.0f)
				snap.baseFlySpeed = character->CharacterMovement->MaxFlySpeed;

			std::lock_guard<std::mutex> lock(g_snapshotMutex);
			g_snapshot = snap;
		}

		// The combo we actually registered with. Config::GetNoClipKey() hands back
		// a shared static buffer, so it is read once here rather than from the
		// render thread every frame — and unregistering must use the same string.
		// Written by the rebind control on the render thread, read there and on
		// shutdown, hence the lock.
		std::mutex g_keyMutex;
		char       g_noClipKey[64] = "";

		void ReadNoClipKey(char* out, size_t outSize)
		{
			std::lock_guard<std::mutex> lock(g_keyMutex);
			snprintf(out, outSize, "%s", g_noClipKey);
		}

		// Local flight doesn't start while a server is still being asked whether it
		// runs movement. Turning it off always works.
		void SetNoClipWanted(bool wanted)
		{
			ModuleHost*       host = g_host.load();
			ModuleServerLink* link = host ? host->ServerLink() : nullptr;
			if (!wanted || !(link && link->Checking())) g_noClipWanted.store(wanted);
		}

		void OnNoClipKeyPressed(EModKey /*key*/, EModKeyEvent /*event*/)
		{
			ModuleHost* host = g_host.load();
			if (!host || !host->MayAct() || !host->FeatureUsable(Features::Movement)) return;

			ModuleServerLink* link = host->ServerLink();
			if (const auto server = link ? link->Flight() : std::nullopt)
				link->RequestFly(!server->fly);
			else
				SetNoClipWanted(!g_noClipWanted.load());
		}

		// Swaps the live registration and persists the new combo. The loader
		// matches an unregistration against the name the bind was created with, so
		// handing it the string we last registered is enough even if it has been
		// rebound from the loader's own config UI in the meantime.
		void ApplyNoClipKey(const char* combo)
		{
			ModuleHost* host = g_host.load();
			if (!host) return;
			IPluginSelf* self = host->Self();
			if (!self || !self->hooks || !self->hooks->Input || !combo || !*combo) return;

			char previous[64];
			{
				std::lock_guard<std::mutex> lock(g_keyMutex);
				if (strcmp(g_noClipKey, combo) == 0) return;

				snprintf(previous, sizeof(previous), "%s", g_noClipKey);
				snprintf(g_noClipKey, sizeof(g_noClipKey), "%s", combo);
			}

			if (previous[0]) self->hooks->Input->UnregisterKeybindByName(previous, EModKeyEvent::Pressed, &OnNoClipKeyPressed);

			self->hooks->Input->RegisterKeybindByName(combo, EModKeyEvent::Pressed, &OnNoClipKeyPressed);
			host->SetNoClipKey(combo);

			LOG_INFO("Movement: no-clip keybind is now %s.", combo);
		}

		// Attribute overrides — FGameplayAttributeData on three attribute sets that are
		// direct members of ACrCharacterPlayerBase (no ability-system traversal):
		// MovementAttributes, MovementSpeedMultiplierAttributes and GemAttributes. Same
		// enable-by-differing-from-default model as player_weapons.cpp, just one flat
		// set of player values instead of per-weapon profiles.
		struct AttrDef
		{
			const char* label;
			const char* key;
			float       defaultValue;
			float       minValue;
			float       maxValue;
			float       step;
			const char* format;
			const char* tooltip;
		};

		// Grouped so the group's row range is a contiguous slice — see kAttrs below.
		enum AttrIndex : int
		{
			// "Speed" group
			kAttrMoveSpeed = 0,
			kAttrMoveSpeedMax,
			kAttrMoveSpeedMin,
			kAttrSprintSpeed,
			// "Jump & Dodge" group
			kAttrJumpHeight,
			kAttrDoubleJumpCost,
			kAttrDodgeCost,
			// "Stamina & Survival" group
			kAttrStaminaRegen,
			kAttrSlideStaminaRegen,
			kAttrFallDamage,
			kAttrZiplineSpeed,
			kAttrCount
		};

		constexpr int kSpeedGroupFirst = kAttrMoveSpeed, kSpeedGroupCount = 4;
		constexpr int kJumpGroupFirst = kAttrJumpHeight, kJumpGroupCount = 3;
		constexpr int kStaminaGroupFirst = kAttrStaminaRegen, kStaminaGroupCount = 4;

		const AttrDef kAttrs[kAttrCount] = {
			{ "Move Speed", "moveSpeed", 1.0f, 0.10f, 10.0f, 0.05f, "%.2fx",
			  "CurrentMovementSpeedMultiplier -- this is what walking/running actually reads.\n"
			  "Multiplies the base value. A movement LEM bonus still adds on top." },
			{ "Move Speed Cap", "moveSpeedMax", 1.0f, 0.10f, 10.0f, 0.05f, "%.2f",
			  "The highest Move Speed multiplier the game will apply. Stock is 10.00. The row\n"
			  "shows off until you change it (1.00 is the same as off); any other value sets the\n"
			  "cap to exactly that number, not a multiplier. The slider tops out at 10.00, so\n"
			  "this row can only lower the cap." },
			{ "Move Speed Floor", "moveSpeedMin", 1.0f, 0.00f, 5.0f, 0.05f, "%.2f",
			  "The game's minimum Move Speed value. Stock is 0.00. The row shows off until you\n"
			  "change it (1.00 is the same as off); any other value sets it to exactly that\n"
			  "number, not a multiplier." },
			{ "Sprint Speed", "sprintSpeed", 1.0f, 0.10f, 5.0f, 0.05f, "%.2fx",
			  "Multiplies the base value. Move Speed and any LEM bonus still add on top." },
			{ "Jump Height", "jumpHeight", 1.0f, 0.10f, 8.0f, 0.05f, "%.2fx",
			  "Multiplies the base jump height/impulse. LEM bonuses still add on top." },
			{ "Double Jump Cost", "doubleJumpCost", 1.0f, 0.00f, 3.0f, 0.05f, "%.2fx",
			  "Multiplies the base stamina cost for double jump. Any LEM discount (e.g.\n"
			  "Airjumper) still applies on top. 0 makes it free." },
			{ "Dodge Cost", "dodgeCost", 1.0f, 0.00f, 3.0f, 0.05f, "%.2fx", "Stamina cost multiplier for dodge/dash. 0 makes it free." },
			{ "Stamina Regen", "staminaRegen", 1.0f, 0.10f, 10.0f, 0.05f, "%.2fx",
			  "Multiplies the base stamina regeneration rate. Any LEM bonus (e.g. Runner)\n"
			  "still adds on top." },
			{ "Slide Stamina Regen", "slideStaminaRegen", 1.0f, 0.10f, 10.0f, 0.05f, "%.2fx",
			  "Multiplies the base regeneration rate while sliding. Any LEM bonus (e.g.\n"
			  "Slidegiver) still adds on top." },
			{ "Fall Damage", "fallDamage", 1.0f, 0.00f, 3.0f, 0.05f, "%.2fx",
			  "Fall damage taken multiplier. 0 removes fall damage entirely." },
			{ "Zipline Speed", "ziplineSpeed", 1.0f, 0.10f, 5.0f, 0.05f, "%.2fx", "Travel speed multiplier while riding a zipline." },
		};

		// Apply() mode per row, aligned with AttrIndex. Multiply composes onto
		// whatever the ability system aggregated (LEM bonuses included); Absolute
		// replaces it outright, which only fits the cap/floor pair below -- those
		// attributes are the literal clamp bounds Move Speed is held between, not a
		// modifier layered on top of one.
		constexpr BetterCheats::ComposedAttribute::Mode kAttrModes[kAttrCount] = {
			BetterCheats::ComposedAttribute::Mode::Multiply, // Move Speed
			BetterCheats::ComposedAttribute::Mode::Absolute, // Move Speed Cap
			BetterCheats::ComposedAttribute::Mode::Absolute, // Move Speed Floor
			BetterCheats::ComposedAttribute::Mode::Multiply, // Sprint Speed
			BetterCheats::ComposedAttribute::Mode::Multiply, // Jump Height
			BetterCheats::ComposedAttribute::Mode::Multiply, // Double Jump Cost
			BetterCheats::ComposedAttribute::Mode::Multiply, // Dodge Cost
			BetterCheats::ComposedAttribute::Mode::Multiply, // Stamina Regen
			BetterCheats::ComposedAttribute::Mode::Multiply, // Slide Stamina Regen
			BetterCheats::ComposedAttribute::Mode::Multiply, // Fall Damage
			BetterCheats::ComposedAttribute::Mode::Multiply, // Zipline Speed
		};

		// Written from RenderImGui (sliders, presets, reset) and read every tick from
		// Tick (ApplyAttributeOverrides) on the game thread.
		std::atomic<float> g_attrValues[kAttrCount];
		std::atomic<bool>  g_attrValuesInit{ false };

		void EnsureAttrDefaults()
		{
			if (g_attrValuesInit.exchange(true)) return;
			for (int a = 0; a < kAttrCount; ++a)
				g_attrValues[a].store(kAttrs[a].defaultValue);
		}

		bool IsAttrActive(int attr)
		{
			return BetterCheats::DiffersFromDefault(g_attrValues[attr].load(), kAttrs[attr].defaultValue);
		}

		std::string AttrConfigKey(const char* leaf)
		{
			return std::string("playerMovement.attr.") + leaf;
		}

		// The three attribute sets are different C++ classes, so a single
		// pointer-to-member array (as player_weapons.cpp uses for its one class)
		// can't span all of them without type erasure. Three small typed binding
		// tables instead -- still declarative, still a one-line add per attribute.
		using AttrField = const PluginField<SDK::FGameplayAttributeData>*;
		using MoveAttr  = AttrField;
		using SpeedAttr = AttrField;
		using GemAttr   = AttrField;

		struct MoveBinding
		{
			int      attr;
			MoveAttr member;
		};
		struct SpeedBinding
		{
			int       attr;
			SpeedAttr member;
		};
		struct GemBinding
		{
			int     attr;
			GemAttr member;
		};

		const MoveBinding kMoveBindings[] = {
			{ kAttrSprintSpeed, &BetterCheats::Fields::CrMovementAttributeSet_SprintSpeedMultiplier },
			{ kAttrJumpHeight, &BetterCheats::Fields::CrMovementAttributeSet_JumpMultiplier },
		};

		const SpeedBinding kSpeedBindings[] = {
			{ kAttrMoveSpeed, &BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier },
			{ kAttrMoveSpeedMax, &BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier },
			{ kAttrMoveSpeedMin, &BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier },
		};

		const GemBinding kGemBindings[] = {
			{ kAttrStaminaRegen, &BetterCheats::Fields::CrGemAttributeSet_StaminaRegenMultiplier },
			{ kAttrSlideStaminaRegen, &BetterCheats::Fields::CrGemAttributeSet_SlideStaminaRegenMultiplier },
			{ kAttrDodgeCost, &BetterCheats::Fields::CrGemAttributeSet_DodgeCostMultiplier },
			{ kAttrDoubleJumpCost, &BetterCheats::Fields::CrGemAttributeSet_DoubleJumpCostMultiplier },
			{ kAttrFallDamage, &BetterCheats::Fields::CrGemAttributeSet_FallDamageMultiplier },
			{ kAttrZiplineSpeed, &BetterCheats::Fields::CrGemAttributeSet_ZiplineSpeedMultiplier },
		};

		// Same contract as SafeMultiplier, for the gameplay-attribute half.
		float SafeAttrValue(int attr)
		{
			return BetterCheats::SafeValue(g_attrValues[attr].load(), kAttrs[attr].defaultValue, kAttrs[attr].minValue,
			                               kAttrs[attr].maxValue);
		}

		// One slot per row in kAttrs, shared across whichever of the three attribute
		// sets actually owns it -- ComposedAttribute only cares about the owner
		// pointer passed to it each call. Max Energy is a raw row (see kRaws below)
		// but composes the same way, since UCrEnergyAttributeSet::MaxEnergy has no
		// reflected base-value setter either. Game-thread only.
		BetterCheats::ComposedAttribute g_composedAttrs[kAttrCount];
		BetterCheats::ComposedAttribute g_composedMaxEnergy;

		// What this module changed in the game and the stock value of each: found again through
		// the object that holds it, undone by row. Game thread only. The shared record is the
		// state every copy of this module in the game can read.
		BetterCheats::GameUndo     g_undo;
		BetterCheats::SharedRecord g_record;

		// BetterCheats's side of the section handover (handover_runtime.h). The module acts on the game
		// only while it owns the section; every change of ownership runs through the plan.
		constexpr const char* kStandaloneName   = "Best Movement"; // the name in the page texts
		constexpr const char* kStandalonePlugin = "BestMovement";  // the name the loader's registry knows it by

		class MovementOps final : public Handover::SectionOps
		{
		public:
			bool Enabled() override;
			bool Supported() override;
			bool LoadSettings() override;
			bool RestoreFromPairs() override;
			bool RecordStock() override { return true; }
			bool SavePairs() override { return true; }
			bool ApplyValues() override { return true; }
			bool UndoList() override;
			bool DropMemory() override;
			bool SaveSettings() override;
			bool Unmap() override;
		};

		MovementOps               g_ops;
		Handover::LoaderHandle    g_loader{ nullptr, [] { return BetterCheats::GetLocalCharacter() != nullptr; } };
		Handover::RegistryAdapter g_registry{ Handover::LoaderRegistrySource(g_loader), kStandalonePlugin };
		Handover::WorldFacts      g_world{ Handover::LoaderWorldSource(g_loader) };
#ifdef BETTERCHEATS_DEV_LOGS
		// The dev menu's pretend standalone: set from the render thread, published to the record on the next tick.
		// While it is on, the registry source also answers that the standalone is running.
		std::atomic<bool>         g_pretendWants{ false };
		std::atomic<bool>         g_pretendPending{ false };
		Handover::PretendRegistry g_sectionRegistry{ g_registry, g_pretendWants };
#else
		Handover::RegistryAdapter& g_sectionRegistry = g_registry;
#endif
		Handover::SectionHandover g_section{ { 0, kStandaloneName }, g_ops, g_sectionRegistry, g_world };
		bool                      g_failureLogged = false;

		// Detects a respawn/world change and drops every composed slot before
		// anything below tries to Apply/Release against an attribute set that may
		// already be gone.
		SDK::ACrCharacterPlayerBase* g_composedCharacter = nullptr;

#ifdef BETTERCHEATS_DEV_LOGS
		// Dev builds only: Move Speed (with its minimum and maximum) and Max Energy as
		// the game holds them on a character this plugin has not touched yet, next to
		// what the plugin last wrote. Reads only. Called before the composed slots are
		// dropped, so the last written values are still there.
		void LogNewCharacterValues(SDK::ACrCharacterPlayerBase* character)
		{
			auto text = [](char (&buf)[32], const float* value)
			{
				if (value)
					std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(*value));
				else
					std::snprintf(buf, sizeof(buf), "n/a");
			};
			auto written = [](char (&buf)[32], const BetterCheats::ComposedAttribute& composed)
			{
				if (composed.IsActive())
					std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(composed.GetWritten()));
				else
					std::snprintf(buf, sizeof(buf), "none");
			};

			SDK::UCrMovementSpeedMultiplierAttributeSet* speed =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_MovementSpeedMultiplierAttributes, character);
			SDK::UCrEnergyAttributeSet* energy =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_EnergyAttributes, character);
			SDK::FGameplayAttributeData* cur =
				BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier.In(speed);
			SDK::FGameplayAttributeData* min =
				BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier.In(speed);
			SDK::FGameplayAttributeData* max =
				BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier.In(speed);
			SDK::FGameplayAttributeData* eng = BetterCheats::Fields::CrEnergyAttributeSet_MaxEnergy.In(energy);

			const float curValue = cur ? cur->CurrentValue : 0.0f;
			const float minValue = min ? min->CurrentValue : 0.0f;
			const float maxValue = max ? max->CurrentValue : 0.0f;
			const float engValue = eng ? eng->CurrentValue : 0.0f;
			char        curText[32], minText[32], maxText[32], engText[32];
			char        curWrit[32], minWrit[32], maxWrit[32], engWrit[32];
			text(curText, cur ? &curValue : nullptr);
			text(minText, min ? &minValue : nullptr);
			text(maxText, max ? &maxValue : nullptr);
			text(engText, eng ? &engValue : nullptr);
			written(curWrit, g_composedAttrs[kAttrMoveSpeed]);
			written(minWrit, g_composedAttrs[kAttrMoveSpeedMin]);
			written(maxWrit, g_composedAttrs[kAttrMoveSpeedMax]);
			written(engWrit, g_composedMaxEnergy);
			LOG_INFO("[dev] new character: MoveSpeed=%s min=%s max=%s lastWritten=%s/%s/%s; MaxEnergy=%s lastWritten=%s", curText, minText,
			         maxText, curWrit, minWrit, maxWrit, engText, engWrit);
		}
#endif

		// One-shot confirmation logging: records in ModLoader.log that both the
		// Tick-side fill and the RenderImGui-side draw have run this session,
		// so a silently-broken live-values pipeline (one side running, the
		// other not) is diagnosable from the log alone instead of guesswork.
		std::atomic<bool> g_loggedTickFill{ false };
		std::atomic<bool> g_loggedRender{ false };

		// Per-row expected/game live readout, indexed like
		// kAttrs/g_composedAttrs. `game` is CurrentValue read fresh at the start of
		// this tick, before we touch it; `expected` is what we intend it to be (the
		// composed result while active, or `game` itself while inactive). Compared
		// pre-write so a lasting mismatch actually means something. `base` is
		// BaseValue (never written by us); `buffed` is the game's own aggregate with
		// LEMs/buffs folded in but before our composition -- ComposedAttribute::
		// GetGame() while active, `game` itself while inactive. `buffed` != `base`
		// is what the "+buff" tag reports. Refreshed from Tick, read from
		// RenderImGui. The raw-field equivalents (g_dbgRawGame/g_dbgRawExpected/
		// g_dbgRawBase/g_dbgRawBuffed, including the Max Energy row -- the one raw
		// row that's actually GAS-backed) live below kRaws.
		std::atomic<float> g_dbgAttrGame[kAttrCount];
		std::atomic<float> g_dbgAttrExpected[kAttrCount];
		std::atomic<float> g_dbgAttrBase[kAttrCount];
		std::atomic<float> g_dbgAttrBuffed[kAttrCount];

		// Movement-component block readout. -1 = not available yet.
		std::atomic<float> g_dbgMaxWalkSpeed{ -1.0f };
		std::atomic<float> g_dbgHorizSpeed{ -1.0f };
		std::atomic<float> g_dbgJumpZVelocity{ -1.0f };
		std::atomic<float> g_dbgStaminaCurrent{ -1.0f };
		std::atomic<float> g_dbgStaminaMax{ -1.0f };

		// Built once: Tick asks for the row names every frame.
		const std::string kMaxEnergyRow = "attr.maxEnergy";

		const std::string& AttrRowName(int a)
		{
			static std::string names[kAttrCount];
			if (names[a].empty()) names[a] = std::string("attr.") + kAttrs[a].key;
			return names[a];
		}

		// The four values the game writes into its own save file: Move Speed, its minimum and
		// maximum, and Max Energy. Each keeps a stock-plus-list pair in the session file next to
		// its undo entry (see stock_pair.h), written before the game value is.
		constexpr const char* kMaxEnergyPairName = "maxEnergy";

		bool IsPairAttr(int a)
		{
			return a == kAttrMoveSpeed || a == kAttrMoveSpeedMin || a == kAttrMoveSpeedMax;
		}

		std::string PairKey(const char* name)
		{
			return std::string("playerMovement.pair.") + name;
		}

		BetterCheats::Handover::StockPair LoadPair(const char* name)
		{
			return BetterCheats::Handover::PairFromJson(Session().Get(PairKey(name), nlohmann::json()));
		}

		void SavePair(const char* name, const BetterCheats::Handover::StockPair& pair)
		{
			Session().Set(PairKey(name), BetterCheats::Handover::PairToJson(pair));
			Session().Commit(true);
		}

		// Run ahead of each game write of a row (GameUndo::Write). A pair row stores its pair
		// first, and only when this value is new to it, so a slider drag does not write the file
		// for a value it has already written. Any other row (name null) has nothing to store.
		struct PairBefore
		{
			const char* name;

			void operator()(float stock, float value) const
			{
				if (!name) return;
				BetterCheats::Handover::StockPair pair = LoadPair(name);
				if (pair.valid && pair.stock == stock && pair.Has(value)) return;
				BetterCheats::Handover::NoteWrite(pair, stock, value);
				SavePair(name, pair);
			}
		};

		// Earlier versions kept a record per row under playerMovement.compose. The four pair rows
		// become a pair with one written value; every other row has no use for its record, since
		// its stock value now lives only in the undo list. Cheap when there is nothing to import.
		void ImportOldRecords()
		{
			auto importPair = [](const char* name)
			{
				if (LoadPair(name).valid) return;
				const std::string                       prefix = std::string("playerMovement.compose.") + name;
				const BetterCheats::Handover::StockPair old    = BetterCheats::Handover::PairFromOldRecord(
					Session().Get(prefix + ".stored", false), Session().Get(prefix + ".game", 0.0f),
					Session().Get(prefix + ".written", 0.0f));
				if (old.valid) SavePair(name, old);
			};
			for (int a = 0; a < kAttrCount; ++a)
				if (IsPairAttr(a)) importPair(kAttrs[a].key);
			importPair(kMaxEnergyPairName);
			Session().Remove("playerMovement.compose");
		}

		// A game save made while a value was changed holds the changed value as if it were the
		// game's own. When the live value is one this mod wrote in an earlier run, the stock value
		// goes back; any other value is the game's, and the first write records it as stock.
		void CheckPairRow(SDK::UObject* obj, SDK::FGameplayAttributeData* attr, const std::string& row, const char* name)
		{
			if (!attr) return;
			BetterCheats::Handover::StockPair        pair = LoadPair(name);
			const BetterCheats::Handover::PairResult result =
				BetterCheats::Handover::CheckPair(g_undo.HasEntry(obj, row), pair, attr->CurrentValue);
			if (result.outcome != BetterCheats::Handover::PairOutcome::Restored) return;

			LOG_INFO("Movement: %s held a value left from an earlier run; put it back to %.4f.", row.c_str(),
			         static_cast<double>(result.restoreTo));
			attr->CurrentValue = result.restoreTo;
			BetterCheats::Handover::ClearPair(pair);
			SavePair(name, pair);
		}

		void CheckPairs(SDK::ACrCharacterPlayerBase* character)
		{
			SDK::UCrMovementSpeedMultiplierAttributeSet* speed =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_MovementSpeedMultiplierAttributes, character);
			CheckPairRow(speed, BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier.In(speed),
			             AttrRowName(kAttrMoveSpeed), kAttrs[kAttrMoveSpeed].key);
			CheckPairRow(speed, BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier.In(speed),
			             AttrRowName(kAttrMoveSpeedMin), kAttrs[kAttrMoveSpeedMin].key);
			CheckPairRow(speed, BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier.In(speed),
			             AttrRowName(kAttrMoveSpeedMax), kAttrs[kAttrMoveSpeedMax].key);

			SDK::UCrEnergyAttributeSet* energy =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_EnergyAttributes, character);
			CheckPairRow(energy, BetterCheats::Fields::CrEnergyAttributeSet_MaxEnergy.In(energy), kMaxEnergyRow, kMaxEnergyPairName);
		}

		// Applies one row and records its expected/game live readout. Captures game
		// (fresh CurrentValue) and, when the row was already active, the previous
		// write BEFORE calling Apply -- comparing pre-write is what makes a lasting
		// mismatch mean something instead of trivially matching what we just wrote.
		template <typename Set>
		void ApplyAttrRow(Set* set, SDK::FGameplayAttributeData& attr, int attrIndex)
		{
			const bool                      active = IsAttrActive(attrIndex);
			const BetterCheats::ComposeStep step   = BetterCheats::ApplyUndoRow(
				g_undo, g_composedAttrs[attrIndex], set, set, attr.CurrentValue, AttrRowName(attrIndex), active, SafeAttrValue(attrIndex),
				kAttrModes[attrIndex], kAttrs[attrIndex].minValue, kAttrs[attrIndex].maxValue, &attr.BaseValue,
				PairBefore{ IsPairAttr(attrIndex) ? kAttrs[attrIndex].key : nullptr });
			const float gameBefore = step.game;
			const float expected   = step.expected;
			// "Buffed" (base + LEMs/buffs, ours excluded): GetGame() reflects what
			// Apply() just composed from -- valid once active. Inactive rows never
			// had that captured, but CurrentValue is already untouched by us, so it
			// already IS base + buffs.
			const float buffed = active ? g_composedAttrs[attrIndex].GetGame() : gameBefore;
			g_dbgAttrGame[attrIndex].store(gameBefore);
			g_dbgAttrExpected[attrIndex].store(expected);
			g_dbgAttrBase[attrIndex].store(attr.BaseValue);
			g_dbgAttrBuffed[attrIndex].store(buffed);
		}

		void ApplyAttributeOverrides(SDK::ACrCharacterPlayerBase* character)
		{
			try
			{
				if (SDK::UCrMovementAttributeSet* set =
				        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_MovementAttributes, character))
					for (const MoveBinding& b : kMoveBindings)
						if (SDK::FGameplayAttributeData* attr = b.member->In(set)) ApplyAttrRow(set, *attr, b.attr);

				if (SDK::UCrMovementSpeedMultiplierAttributeSet* set = BetterCheats::Fields::ValueOr(
						BetterCheats::Fields::CrCharacterPlayerBase_MovementSpeedMultiplierAttributes, character))
					for (const SpeedBinding& b : kSpeedBindings)
						if (SDK::FGameplayAttributeData* attr = b.member->In(set)) ApplyAttrRow(set, *attr, b.attr);

				if (SDK::UCrGemAttributeSet* set =
				        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_GemAttributes, character))
					for (const GemBinding& b : kGemBindings)
						if (SDK::FGameplayAttributeData* attr = b.member->In(set)) ApplyAttrRow(set, *attr, b.attr);

				if (!g_loggedTickFill.exchange(true)) LOG_INFO("Movement: live values first filled by Tick.");
			}
			catch (...)
			{
			}
		}

		// Raw movement fields: plain engine/config floats on the player's own movement
		// component and character actor (per-player instances, never a CDO or shared
		// singleton), as opposed to the gameplay-attribute multipliers above. Shipped
		// values aren't known from the headers, so the UI edits a multiplier of the
		// field's stock value, which the undo list keeps while the row is on.
		enum RawIndex : int
		{
			kRawNormalSpeed = 0,
			kRawSprintSpeed,
			kRawCrouchSpeed,
			kRawADSSpeed,
			kRawAccel,
			kRawSprintRamp,
			kRawMaxAccel,
			kRawGroundFriction,
			kRawBrakingWalk,

			kRawJumpZ,
			kRawGravity,
			kRawAirControl,
			kRawCoyote,
			kRawStepHeight,
			kRawAirFriction,

			kRawDashDistance,
			kRawDashDuration,
			kRawDashCooldown,
			kRawDashEnergy,
			kRawAirDashes,

			kRawSlideMaxSpeed,
			kRawSlideImpulse,
			kRawSlideGravity,
			kRawSlideFriction,

			kRawZipSpeed,
			kRawZipAccel,

			kRawMaxEnergy,
			kRawRegenDelay,
			kRawSprintDrain,
			kRawRegenRate,
			kRawJumpEnergy,
			kRawDoubleJumpEnergy,
			kRawCount
		};

		struct RawDef
		{
			const char* label;
			const char* key;
			float       minValue;
			float       maxValue;
			const char* tooltip;
		};

		const RawDef kRaws[kRawCount] = {
			{ "Walk", "normalSpeed", 0.10f, 10.0f,
			  "Base ground speed, a second multiplier on top of Move Speed (1.10x on\neach walks 1.21x). The sprint state machine feeds it into the movement\ncomponent every frame." },
			{ "Sprint", "sprintSpeed", 0.10f, 10.0f, "Speed while sprinting, a second multiplier on top of Move Speed." },
			{ "Crouch", "crouchSpeed", 0.10f, 10.0f, "Speed while crouched, a second multiplier on top of Move Speed." },
			{ "Aiming", "adsSpeed", 0.10f, 10.0f, "Speed while aiming down sights, a second multiplier on top of Move Speed." },
			{ "Acceleration", "accel", 0.10f, 20.0f, "How fast you reach top speed and how fast you stop." },
			{ "Sprint Ramp Time", "sprintRamp", 0.00f, 5.0f, "Time spent accelerating into a sprint. 0 makes sprint instant." },
			{ "Max Acceleration", "maxAccel", 0.10f, 20.0f, "Movement component acceleration ceiling." },
			{ "Ground Friction", "groundFric", 0.00f, 5.0f, "Grip. Lower is slidier; 0 is ice." },
			{ "Braking (ground)", "brakeWalk", 0.00f, 5.0f, "Deceleration when you stop walking. 0 means you coast." },

			{ "Jump Velocity", "jumpZ", 0.10f, 10.0f, "Upward impulse of a jump." },
			{ "Gravity Scale", "gravity", 0.00f, 5.0f, "Gravity applied to you only. 0 is weightless; below 1 is moon-like." },
			{ "Air Control", "airControl", 0.00f, 20.0f, "How much steering you have mid-air." },
			{ "Coyote Time", "coyote", 0.00f, 20.0f, "Grace period to still jump after walking off an edge." },
			{ "Step Height", "stepHeight", 0.10f, 20.0f, "How tall a ledge you walk up without jumping." },
			{ "Air Friction", "airFriction", 0.00f, 5.0f, "Lateral friction while falling." },

			{ "Dash Distance", "dashDist", 0.10f, 10.0f, "How far a dash carries you." },
			{ "Dash Duration", "dashTime", 0.10f, 5.0f, "How long the dash takes. Shorter with the same distance is faster." },
			{ "Dash Cooldown", "dashCd", 0.00f, 3.0f, "Delay between dashes. 0 removes the cooldown." },
			{ "Dash Energy Cost", "dashEnergy", 0.00f, 3.0f, "Energy a dash costs. 0 makes it free." },
			{ "Max Air Dashes", "airDashes", 1.00f, 20.0f, "How many dashes you get before touching the ground again." },

			{ "Max Slide Speed", "slideMax", 0.10f, 10.0f, "Top speed a slide can reach." },
			{ "Slide Impulse", "slideImpulse", 0.10f, 10.0f, "Kick you get entering a slide." },
			{ "Slide Gravity", "slideGravity", 0.00f, 5.0f, "Downhill pull while sliding." },
			{ "Slide Friction", "slideFric", 0.00f, 5.0f, "Slide drag. 0 means a slide never scrubs speed." },

			{ "Base Speed", "zipSpeed", 0.10f, 10.0f, "Travel speed on a zipline (your rider, not the zipline itself)." },
			{ "Ramp Up", "zipAccel", 0.10f, 10.0f, "How fast you get up to zipline speed." },

			{ "Max Energy", "maxEnergy", 0.10f, 20.0f,
			  "Size of the stamina pool. Sprint, jump and dash all draw from it.\nMultiplies the base value. A LEM bonus (e.g. Endurancegiver) still\nadds on top." },
			{ "Regen Delay", "regenDelay", 0.00f, 3.0f, "Pause before energy starts refilling. 0 regenerates immediately." },
			{ "Sprint Drain", "sprintDrain", 0.00f, 3.0f, "Energy burned while sprinting. 0 makes sprinting free." },
			{ "Regen Rate", "regenRate", 0.10f, 20.0f, "How fast energy refills." },
			{ "Jump Energy Cost", "jumpEnergy", 0.00f, 3.0f, "Energy a jump costs. 0 makes it free." },
			{ "Double Jump Energy", "dblJumpEnergy", 0.00f, 3.0f, "Energy a double jump costs. 0 makes it free." },
		};

		// Written from RenderImGui (sliders, presets, reset), read every tick from
		// Tick (ApplyRawOverrides) on the game thread. A row at 1.0x is off, and Tick puts
		// its stock value back; the panel renders on the render thread and every SDK write in
		// this module happens from Tick.
		std::atomic<float> g_rawValues[kRawCount]; // the multiplier the player edits
		std::atomic<bool>  g_rawValuesInit{ false };

		// For the panel and the dev log, filled each tick: the field's stock value (the undo
		// entry's while this mod changes it, else the live value). The flag says a character
		// was read this session, so the rows have stock values to show.
		std::atomic<float> g_rawStock[kRawCount];
		std::atomic<bool>  g_characterRead{ false };

		// Expected/game live readout for the raw rows, same contract as
		// g_dbgAttrGame/g_dbgAttrExpected above (see that comment). kRawMaxEnergy's
		// slot is filled from g_composedMaxEnergy instead of stock*multiplier,
		// since that row composes rather than writing a stock multiple.
		// g_dbgRawBase/g_dbgRawBuffed are meaningful only for kRawMaxEnergy -- the
		// one raw row backed by a real GAS attribute with its own BaseValue; every
		// other raw row is a plain engine field with no base/buff split, so those
		// slots are left unused and never rendered.
		std::atomic<float> g_dbgRawGame[kRawCount];
		std::atomic<float> g_dbgRawExpected[kRawCount];
		std::atomic<float> g_dbgRawBase[kRawCount];
		std::atomic<float> g_dbgRawBuffed[kRawCount];

		void EnsureRawDefaults()
		{
			if (g_rawValuesInit.exchange(true)) return;
			for (int r = 0; r < kRawCount; ++r)
			{
				g_rawValues[r].store(1.0f);
				g_rawStock[r].store(0.0f);
			}
		}

		bool IsRawActive(int raw)
		{
			return g_characterRead.load() && g_rawValuesInit.load() && BetterCheats::DiffersFromDefault(g_rawValues[raw].load(), 1.0f);
		}

		std::string RawConfigKey(const char* leaf)
		{
			return std::string("playerMovement.raw.") + leaf;
		}

		std::string RawBaselineKey(const char* leaf)
		{
			return std::string("playerMovement.baseline.") + leaf;
		}

		const std::string& RawRowName(int raw)
		{
			static std::string names[kRawCount];
			if (names[raw].empty()) names[raw] = std::string("raw.") + kRaws[raw].key;
			return names[raw];
		}

		// Binding tables. Two owners, both per-player instances. A game-declared
		// member is a map field; one the engine's UCharacterMovementComponent
		// declares stays a compile-time pointer to member, which the engine
		// version fixes.
		using CompF      = float SDK::UCrCharacterMovementComponent::*;
		using FloatField = const PluginField<float>*;

		struct CompBind
		{
			int        raw;
			FloatField field;
			CompF      engine;
		};
		struct CharBind
		{
			int        raw;
			FloatField field;
		};

		// The row's float in the component, or null when the field did not resolve.
		float* CompSlot(SDK::UCrCharacterMovementComponent* move, const CompBind& bind)
		{
			return bind.field ? bind.field->In(move) : &(move->*bind.engine);
		}

		const CompBind kCompBinds[] = {
			{ kRawMaxAccel, nullptr, &SDK::UCrCharacterMovementComponent::MaxAcceleration },
			{ kRawGroundFriction, nullptr, &SDK::UCrCharacterMovementComponent::GroundFriction },
			{ kRawBrakingWalk, nullptr, &SDK::UCrCharacterMovementComponent::BrakingDecelerationWalking },
			{ kRawJumpZ, nullptr, &SDK::UCrCharacterMovementComponent::JumpZVelocity },
			{ kRawGravity, nullptr, &SDK::UCrCharacterMovementComponent::GravityScale },
			{ kRawAirControl, nullptr, &SDK::UCrCharacterMovementComponent::AirControl },
			{ kRawStepHeight, nullptr, &SDK::UCrCharacterMovementComponent::MaxStepHeight },
			{ kRawAirFriction, nullptr, &SDK::UCrCharacterMovementComponent::FallingLateralFriction },
			{ kRawCoyote, &BetterCheats::Fields::CrCharacterMovementComponent_CoyoteTime, nullptr },
			{ kRawDashDistance, &BetterCheats::Fields::CrCharacterMovementComponent_MaxDashDistance, nullptr },
			{ kRawDashDuration, &BetterCheats::Fields::CrCharacterMovementComponent_DashDuration, nullptr },
			{ kRawDashCooldown, &BetterCheats::Fields::CrCharacterMovementComponent_DashCooldownSeconds, nullptr },
			{ kRawDashEnergy, &BetterCheats::Fields::CrCharacterMovementComponent_DashEnergyCostBase, nullptr },
			{ kRawSlideMaxSpeed, &BetterCheats::Fields::CrCharacterMovementComponent_MaxSlideSpeed, nullptr },
			{ kRawSlideImpulse, &BetterCheats::Fields::CrCharacterMovementComponent_SlideEnterImpulse, nullptr },
			{ kRawSlideGravity, &BetterCheats::Fields::CrCharacterMovementComponent_SlideGravityForce, nullptr },
			{ kRawSlideFriction, &BetterCheats::Fields::CrCharacterMovementComponent_SlideFrictionFactor, nullptr },
			{ kRawZipSpeed, &BetterCheats::Fields::CrCharacterMovementComponent_DefaultZiplineSpeed, nullptr },
			{ kRawZipAccel, &BetterCheats::Fields::CrCharacterMovementComponent_DefaultZiplineAcceleration, nullptr },
			{ kRawJumpEnergy, &BetterCheats::Fields::CrCharacterMovementComponent_JumpEnergyCost, nullptr },
		};
		constexpr int kCompBindCount = static_cast<int>(sizeof(kCompBinds) / sizeof(kCompBinds[0]));

		const CharBind kCharBinds[] = {
			{ kRawNormalSpeed, &BetterCheats::Fields::CrCharacterPlayerBase_NormalMoveSpeed },
			{ kRawSprintSpeed, &BetterCheats::Fields::CrCharacterPlayerBase_SprintMoveSpeed },
			{ kRawCrouchSpeed, &BetterCheats::Fields::CrCharacterPlayerBase_CrouchedMoveSpeed },
			{ kRawADSSpeed, &BetterCheats::Fields::CrCharacterPlayerBase_ADSMoveSpeed },
			{ kRawAccel, &BetterCheats::Fields::CrCharacterPlayerBase_AccelerationAndDeceleration },
			{ kRawSprintRamp, &BetterCheats::Fields::CrCharacterPlayerBase_DurationOfAccelerationToSprint },
			{ kRawSprintDrain, &BetterCheats::Fields::CrCharacterPlayerBase_EnergyLoweringMultiplierDuringSprint },
			{ kRawRegenRate, &BetterCheats::Fields::CrCharacterPlayerBase_NormalEnergyRestorationRate },
			{ kRawDoubleJumpEnergy, &BetterCheats::Fields::CrCharacterPlayerBase_DoubleJumpEnergyUsage },
		};
		constexpr int kCharBindCount = static_cast<int>(sizeof(kCharBinds) / sizeof(kCharBinds[0]));

#ifdef BETTERCHEATS_DEV_LOGS
		// Dev builds only: the raw fields as the game holds them on a character this plugin has
		// not touched yet, next to what the undo list kept for that row from the character before
		// (the stock value and the last value written), if it has an entry. Reads only. Called
		// before the list is undone, so those entries are still there.
		void LogNewCharacterRawValues(SDK::ACrCharacterPlayerBase* character)
		{
			auto log = [](int raw, const float* found)
			{
				char foundText[32] = "n/a", stockText[32] = "none", writtenText[32] = "none";
				if (found) std::snprintf(foundText, sizeof(foundText), "%.4f", static_cast<double>(*found));
				for (const BetterCheats::Handover::UndoEntry& entry : g_undo.List().Entries())
					if (entry.row == RawRowName(raw))
					{
						std::snprintf(stockText, sizeof(stockText), "%.4f", static_cast<double>(entry.stock));
						std::snprintf(writtenText, sizeof(writtenText), "%.4f", static_cast<double>(entry.LastWritten()));
						break;
					}
				LOG_INFO("[dev] new character: raw %s found=%s entryStock=%s lastWritten=%s", kRaws[raw].key, foundText, stockText,
				         writtenText);
			};

			SDK::UCrCharacterMovementComponent* move =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_CrCharacterMovementComponent, character);
			for (const CompBind& bind : kCompBinds)
				log(bind.raw, move ? CompSlot(move, bind) : nullptr);
			for (const CharBind& bind : kCharBinds)
				log(bind.raw, bind.field->In(character));

			const int*  airDashes      = BetterCheats::Fields::CrCharacterMovementComponent_MaxAirDashesToExecute.In(move);
			const float airDashesFound = airDashes ? static_cast<float>(*airDashes) : 0.0f;
			log(kRawAirDashes, airDashes ? &airDashesFound : nullptr);

			log(kRawRegenDelay, BetterCheats::Fields::CrEnergyLogicComponent_DelayBeforeEnergyRegeneration.In(BetterCheats::Fields::ValueOr(
									BetterCheats::Fields::CrCharacterPlayerBase_EnergyLogicComponent, character)));
		}
#endif

		// Earlier versions kept the stock value of every raw field in the session file
		// (playerMovement.baseline.<key>) and wrote baseline * multiplier into the game. When the
		// game was closed with a row on, the field still holds that product: it goes back to the
		// baseline, once. The saved multipliers stay as they are.
		template <class T>
		void RepairOldBaseline(int raw, bool captured, T* slot)
		{
			if (!slot) return;
			const float                                     baseline = Session().Get(RawBaselineKey(kRaws[raw].key), 0.0f);
			const float                                     saved    = Session().Get(RawConfigKey(kRaws[raw].key), 1.0f);
			const BetterCheats::Handover::OldBaselineRepair fix      = BetterCheats::Handover::RepairFromOldBaseline(
				captured, baseline, BetterCheats::SafeValue(saved, 1.0f, kRaws[raw].minValue, kRaws[raw].maxValue),
				static_cast<float>(*slot), std::is_integral_v<T>);
			if (!fix.restore) return;
			*slot = static_cast<T>(std::is_integral_v<T> ? fix.restoreTo + 0.5f : fix.restoreTo);
			LOG_INFO("Movement: %s held a value left from an earlier run; put it back to %.4f.", kRaws[raw].label,
			         static_cast<double>(fix.restoreTo));
		}

		void ImportOldBaselines(SDK::ACrCharacterPlayerBase* character)
		{
			const bool captured = Session().Get("playerMovement.baselineCaptured", false);
			if (captured)
			{
				if (SDK::UCrCharacterMovementComponent* move =
				        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_CrCharacterMovementComponent, character))
				{
					for (const CompBind& bind : kCompBinds)
						RepairOldBaseline(bind.raw, captured, CompSlot(move, bind));
					RepairOldBaseline(kRawAirDashes, captured,
					                  BetterCheats::Fields::CrCharacterMovementComponent_MaxAirDashesToExecute.In(move));
				}
				for (const CharBind& bind : kCharBinds)
					RepairOldBaseline(bind.raw, captured, bind.field->In(character));
				RepairOldBaseline(
					kRawRegenDelay, captured,
					BetterCheats::Fields::CrEnergyLogicComponent_DelayBeforeEnergyRegeneration.In(
						BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_EnergyLogicComponent, character)));
			}
			Session().Remove("playerMovement.baseline");
			Session().Remove("playerMovement.baselineCaptured");
		}

		// A respawn or world change replaces the pawn. Everything the old one was given goes back
		// (its objects fail the identity check and drop), before anything below tries to apply or
		// release against an attribute set that no longer belongs to the current pawn. Then the
		// new pawn's old saved values are cleaned up and its four saved values are checked (the
		// new-character plan: undo list, then the pairs; RestoreFromPairs does the clean-up). False:
		// the session is not there yet, so its pairs cannot be read; try again next tick and
		// leave the pawn alone until then.
		bool BeginCharacter(SDK::ACrCharacterPlayerBase* character)
		{
			if (character == g_composedCharacter) return true;
			if (character && Session().Generation() == 0) return false;
#ifdef BETTERCHEATS_DEV_LOGS
			if (character)
			{
				LogNewCharacterValues(character);
				LogNewCharacterRawValues(character);
			}
#endif
			g_composedCharacter = character;
			g_section.OnNewCharacter();
			return true;
		}

		// Nothing reaches a game field without passing through here.
		//
		// A row declares its own safe range, and the movement-critical ones (the gait
		// speeds and acceleration) declare a MINIMUM above zero -- so no combination of
		// stale config, a corrupt value or a bad edit can multiply the player's speed by
		// zero and strand them. Rows where zero is a legitimate setting (gravity, dash
		// cooldown, sprint drain) declare a minimum of 0 and keep it.
		float SafeMultiplier(int raw)
		{
			return BetterCheats::SafeValue(g_rawValues[raw].load(), 1.0f, kRaws[raw].minValue, kRaws[raw].maxValue);
		}

		// One raw field of `obj`: while its row is on, stock * multiplier goes in through the undo
		// list (which keeps the stock value); a row at 1.0x puts the stock value back. A count
		// is written as the nearest whole number, which is also the number the list compares with.
		// The write is compared first: once a row settles, re-deriving the same target every tick
		// is a write the game never asked for. Also records the expected/game live readout --
		// `want` while on, the field's own pre-write value while off.
		template <class T>
		void ApplyRawField(SDK::UObject* obj, T* slot, int raw)
		{
			constexpr bool     whole      = std::is_integral_v<T>;
			const float        gameBefore = static_cast<float>(*slot);
			const std::string& row        = RawRowName(raw);
			float              stock      = gameBefore;
			float              expected   = gameBefore;
			if (IsRawActive(raw))
			{
				stock      = g_undo.StockOr(obj, row, gameBefore);
				float want = stock * SafeMultiplier(raw);
				if (whole) want = static_cast<float>(static_cast<int>(want + 0.5f));
				if (gameBefore != want)
					g_undo.Write(obj, slot, row, want, whole ? BetterCheats::SlotKind::Int32 : BetterCheats::SlotKind::Float);
				expected = want;
			}
			else
			{
				g_undo.UndoRow(obj, row);
				stock = static_cast<float>(*slot);
			}
			g_rawStock[raw].store(stock);
			g_dbgRawGame[raw].store(gameBefore);
			g_dbgRawExpected[raw].store(expected);
		}

		void ApplyRawOverrides(SDK::ACrCharacterPlayerBase* character)
		{
			// g_rawValuesInit matters: a zero-initialised multiplier table reads as
			// "every row active" and multiplies the player's speed by 0.0, which
			// looks exactly like the game freezing.
			if (!g_rawValuesInit.load()) return;

			SDK::UCrCharacterMovementComponent* move =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_CrCharacterMovementComponent, character);
			if (!move) return;

			// Live-values block: read regardless of which rows are active, so the
			// panel always shows what the game currently has.
			g_dbgMaxWalkSpeed.store(move->MaxWalkSpeed);
			g_dbgJumpZVelocity.store(move->JumpZVelocity);
			{
				const SDK::FVector& vel = move->Velocity;
				g_dbgHorizSpeed.store(static_cast<float>(std::sqrt(vel.X * vel.X + vel.Y * vel.Y)));
			}

			for (int i = 0; i < kCompBindCount; ++i)
				if (float* slot = CompSlot(move, kCompBinds[i])) ApplyRawField(move, slot, kCompBinds[i].raw);

			for (int i = 0; i < kCharBindCount; ++i)
				if (float* slot = kCharBinds[i].field->In(character)) ApplyRawField(character, slot, kCharBinds[i].raw);

			if (int* airDashes = BetterCheats::Fields::CrCharacterMovementComponent_MaxAirDashesToExecute.In(move))
				ApplyRawField(move, airDashes, kRawAirDashes);

			// Max Energy composes onto the live game value instead of a stock
			// multiple (see g_composedMaxEnergy) -- ComposedAttribute::Apply/Release
			// already compare before writing.
			SDK::UCrEnergyAttributeSet* energy =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_EnergyAttributes, character);
			SDK::FGameplayAttributeData* maxEnergy     = BetterCheats::Fields::CrEnergyAttributeSet_MaxEnergy.In(energy);
			SDK::FGameplayAttributeData* currentEnergy = BetterCheats::Fields::CrEnergyAttributeSet_CurrentEnergy.In(energy);
			if (maxEnergy && currentEnergy)
			{
				const bool                      active = IsRawActive(kRawMaxEnergy);
				const BetterCheats::ComposeStep step =
					BetterCheats::ApplyUndoRow(g_undo, g_composedMaxEnergy, energy, energy, maxEnergy->CurrentValue, kMaxEnergyRow, active,
					                           SafeMultiplier(kRawMaxEnergy), BetterCheats::ComposedAttribute::Mode::Multiply,
					                           kMaxEnergyFloor, kMaxEnergyCeiling, &maxEnergy->BaseValue, PairBefore{ kMaxEnergyPairName });
				const float gameBefore = step.game;
				const float expected   = step.expected;
				const float buffed     = active ? g_composedMaxEnergy.GetGame() : gameBefore;
				g_dbgRawGame[kRawMaxEnergy].store(gameBefore);
				g_dbgRawExpected[kRawMaxEnergy].store(expected);
				g_dbgRawBase[kRawMaxEnergy].store(maxEnergy->BaseValue);
				g_dbgRawBuffed[kRawMaxEnergy].store(buffed);

				// Live-values block: stamina current/max, read here since EnergyAttributes
				// is already resolved.
				g_dbgStaminaCurrent.store(currentEnergy->CurrentValue);
				g_dbgStaminaMax.store(maxEnergy->CurrentValue);
			}

			if (SDK::UCrEnergyLogicComponent* logic =
			        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_EnergyLogicComponent, character))
			{
				if (float* delay = BetterCheats::Fields::CrEnergyLogicComponent_DelayBeforeEnergyRegeneration.In(logic))
					ApplyRawField(logic, delay, kRawRegenDelay);
			}
		}

		struct PresetVal
		{
			int   attr;
			float value;
		};
		struct PresetRaw
		{
			int   raw;
			float value;
		};

		struct Preset
		{
			const char* label;
			const char* tooltip;
			const char* credit; // original mod this is modelled on, or null
			PresetVal   vals[6];
			PresetRaw   raws[8]; // component/actor fields, same multiplier model
		};

		const Preset kPresets[] = {
			{ "My Player Enhancements",
			  "Speed, jump, dash and slide with faster stamina regen -- a moderate\n"
			  "all-round mobility boost.",
			  "Recreates the pre-Update-2 pak mod 'My Player Enhancements'",
			  { { kAttrMoveSpeed, 1.25f },
			    { kAttrSprintSpeed, 1.25f },
			    { kAttrJumpHeight, 1.35f },
			    { kAttrDodgeCost, 0.50f },
			    { kAttrStaminaRegen, 1.75f },
			    { kAttrSlideStaminaRegen, 1.75f } },
			  { { kRawJumpZ, 1.35f }, { kRawDashCooldown, 0.60f }, { kRawSlideMaxSpeed, 1.25f }, { kRawRegenRate, 1.75f }, { -1, 0.0f } } },

			{ "Sonic Mode",
			  "Very high move, sprint and zipline speed.",
			  nullptr,
			  { { kAttrMoveSpeed, 5.00f }, { kAttrSprintSpeed, 5.00f }, { kAttrZiplineSpeed, 3.00f }, { -1, 0.0f } },
			  { { kRawCrouchSpeed, 3.00f },
			    { kRawAccel, 3.00f },
			    { kRawMaxAccel, 3.00f },
			    { kRawZipSpeed, 3.00f },
			    { kRawSprintRamp, 0.10f },
			    { -1, 0.0f } } },

			{ "Moon Hop",
			  "Low gravity for real -- long floaty jumps, full air control and no fall\n"
			  "damage, with near-free double jumps.",
			  nullptr,
			  { { kAttrFallDamage, 0.00f }, { kAttrJumpHeight, 4.00f }, { kAttrDoubleJumpCost, 0.05f }, { -1, 0.0f } },
			  { { kRawGravity, 0.20f },
			    { kRawJumpZ, 2.50f },
			    { kRawAirControl, 4.00f },
			    { kRawAirFriction, 0.30f },
			    { kRawDoubleJumpEnergy, 0.05f },
			    { -1, 0.0f } } },

			{ "Endless Momentum",
			  "Near-free dodges and double jumps backed by near-instant stamina regen --\n"
			  "spam both without ever running dry.",
			  nullptr,
			  { { kAttrDodgeCost, 0.05f },
			    { kAttrDoubleJumpCost, 0.05f },
			    { kAttrStaminaRegen, 8.00f },
			    { kAttrSlideStaminaRegen, 8.00f },
			    { -1, 0.0f } },
			  { { kRawDashEnergy, 0.05f },
			    { kRawDashCooldown, 0.00f },
			    { kRawJumpEnergy, 0.05f },
			    { kRawDoubleJumpEnergy, 0.05f },
			    { kRawRegenRate, 8.00f },
			    { kRawRegenDelay, 0.00f },
			    { kRawSprintDrain, 0.00f },
			    { -1, 0.0f } } },
		};
		constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

		// The one place a raw multiplier is stored. Back at 1.0 the row is off and the next tick
		// puts its stock value back -- for a slider drag, a preset, a cascade and a reset alike.
		void StoreRaw(int r, float value)
		{
			g_rawValues[r].store(value);
			Session().Set(RawConfigKey(kRaws[r].key), value);
		}

		void ResetAllAttrs()
		{
			for (int a = 0; a < kAttrCount; ++a)
			{
				g_attrValues[a].store(kAttrs[a].defaultValue);
				Session().Set(AttrConfigKey(kAttrs[a].key), kAttrs[a].defaultValue);
			}
			for (int r = 0; r < kRawCount; ++r)
			{
				StoreRaw(r, 1.0f);
			}
		}

#ifdef BETTERCHEATS_DEV_LOGS
		// Dev only, read-only: one line per gait change, so the log shows which speed
		// rows the game applies on top of Move Speed. The game exposes no aiming flag,
		// so aiming reads as the gait underneath it.
		struct SpeedStateRow
		{
			const char* name;
			int         raw;
		};

		void FormatOptional(char* out, size_t size, const float* value)
		{
			if (value)
				snprintf(out, size, "%.4f", *value);
			else
				snprintf(out, size, "n/a");
		}

		struct GaitReads
		{
			float maxSpeed = 0.0f, maxCrouch = 0.0f, attr = 0.0f, raw = 0.0f, stock = 0.0f;
			bool  haveMax = false, haveCrouch = false, haveAttr = false, haveRaw = false, haveStock = false;
		};

		const SpeedStateRow kSpeedRows[] = { { "walk", kRawNormalSpeed }, { "sprint", kRawSprintSpeed }, { "crouch", kRawCrouchSpeed } };

		/// The gait the character is in: 0 walk, 1 sprint, 2 crouch.
		int GaitIndex(const SDK::ACrCharacterPlayerBase* character)
		{
			return character->IsSprinting() ? 1 : (character->bIsCrouched ? 2 : 0);
		}

		/// Reads the members the speed log prints for one gait; each is flagged when unreadable.
		GaitReads ReadGait(SDK::ACrCharacterPlayerBase* character, const SpeedStateRow& row)
		{
			GaitReads out;
			if (SDK::UCrCharacterMovementComponent* move =
			        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_CrCharacterMovementComponent, character))
			{
				out.maxSpeed   = move->MaxWalkSpeed;
				out.haveMax    = true;
				out.maxCrouch  = move->MaxWalkSpeedCrouched;
				out.haveCrouch = true;
			}
			if (SDK::UCrMovementSpeedMultiplierAttributeSet* set =
			        BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_MovementSpeedMultiplierAttributes, character))
				if (SDK::FGameplayAttributeData* data =
				        BetterCheats::Fields::CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier.In(set))
				{
					out.attr     = data->CurrentValue;
					out.haveAttr = true;
				}
			for (const CharBind& bind : kCharBinds)
				if (bind.raw == row.raw)
					if (const float* slot = bind.field->In(character))
					{
						out.raw     = *slot;
						out.haveRaw = true;
					}
			if (g_characterRead.load())
			{
				out.stock     = g_rawStock[row.raw].load();
				out.haveStock = true;
			}
			return out;
		}

		void LogSpeedState(SDK::ACrCharacterPlayerBase* character)
		{
			static int       s_state   = -1;
			static ULONGLONG s_lastLog = 0;

			const int stateIndex = GaitIndex(character);
			if (stateIndex == s_state) return;
			const ULONGLONG now = GetTickCount64();
			if (now - s_lastLog < 250) return; // flicker: try again on a later tick
			s_state   = stateIndex;
			s_lastLog = now;

			const SpeedStateRow& row = kSpeedRows[stateIndex];
			const GaitReads      g   = ReadGait(character, row);

			char maxText[24], attrText[24], rawText[24], stockText[24];
			FormatOptional(maxText, sizeof(maxText), g.haveMax ? &g.maxSpeed : nullptr);
			FormatOptional(attrText, sizeof(attrText), g.haveAttr ? &g.attr : nullptr);
			FormatOptional(rawText, sizeof(rawText), g.haveRaw ? &g.raw : nullptr);
			FormatOptional(stockText, sizeof(stockText), g.haveStock ? &g.stock : nullptr);
			LOG_INFO("[dev] speed state: state=%s maxSpeed=%s attr=%s raw=%s stock=%s", row.name, maxText, attrText, rawText, stockText);
		}

		/// About a second after a gait change, once, while the character is still in that
		/// gait: the horizontal speed it actually reached, next to the members that could
		/// explain it. A gait change inside the window drops it and starts a new one.
		void LogSpeedSettled(SDK::ACrCharacterPlayerBase* character)
		{
			static BetterCheats::SpeedSettleWindow s_window;

			const int       stateIndex = GaitIndex(character);
			const ULONGLONG now        = GetTickCount64();
			s_window.Observe(stateIndex, now);

			SDK::UCrCharacterMovementComponent* move =
				BetterCheats::Fields::ValueOr(BetterCheats::Fields::CrCharacterPlayerBase_CrCharacterMovementComponent, character);
			if (move) s_window.AddSample(static_cast<float>(move->Velocity.X), static_cast<float>(move->Velocity.Y));
			if (!s_window.Due(now)) return;
			s_window.Close();

			const SpeedStateRow& row = kSpeedRows[stateIndex];
			const GaitReads      g   = ReadGait(character, row);

			char maxText[24], crouchText[24], attrText[24], rawText[24], stockText[24];
			FormatOptional(maxText, sizeof(maxText), g.haveMax ? &g.maxSpeed : nullptr);
			FormatOptional(crouchText, sizeof(crouchText), g.haveCrouch ? &g.maxCrouch : nullptr);
			FormatOptional(attrText, sizeof(attrText), g.haveAttr ? &g.attr : nullptr);
			FormatOptional(rawText, sizeof(rawText), g.haveRaw ? &g.raw : nullptr);
			FormatOptional(stockText, sizeof(stockText), g.haveStock ? &g.stock : nullptr);
			LOG_INFO("[dev] speed settled: state=%s speed=%.1f maxWalk=%s maxCrouch=%s attr=%s raw=%s stock=%s", row.name, s_window.Peak(),
			         maxText, crouchText, attrText, rawText, stockText);
		}
#endif

		// A headline attribute whose game-side effect actually comes from raw fields
		// carries those fields with it. Zipline Speed drives the rider's zipline
		// speed, which the game takes from the movement component rather than from
		// ZiplineSpeedMultiplier. A master multiplier that left it behind would look
		// applied and do nothing. Each one stays editable afterwards. Move Speed
		// carries nothing: the game already applies it to the walk, sprint, crouch
		// and aiming rows, so a copy in any of them would apply it twice.
		const int     kCascadeZiplineSpeed[]    = { kRawZipSpeed };
		constexpr int kCascadeZiplineSpeedCount = static_cast<int>(sizeof(kCascadeZiplineSpeed) / sizeof(kCascadeZiplineSpeed[0]));

		void CascadeToRaws(float value, const int* raws, int count)
		{
			for (int i = 0; i < count; ++i)
			{
				const int r = raws[i];
				float     v = value;
				if (v < kRaws[r].minValue) v = kRaws[r].minValue;
				if (v > kRaws[r].maxValue) v = kRaws[r].maxValue;
				StoreRaw(r, v);
			}
		}

		void CascadeAttr(int attr, float value)
		{
			if (attr == kAttrZiplineSpeed) CascadeToRaws(value, kCascadeZiplineSpeed, kCascadeZiplineSpeedCount);
		}

		void ApplyPreset(const Preset& preset)
		{
			for (const PresetVal& v : preset.vals)
			{
				if (v.attr < 0) break;
				g_attrValues[v.attr].store(v.value);
				Session().Set(AttrConfigKey(kAttrs[v.attr].key), v.value);
			}
			for (const PresetRaw& r : preset.raws)
			{
				if (r.raw < 0) break;
				StoreRaw(r.raw, r.value);
			}
			LOG_INFO("Movement: applied preset '%s'.", preset.label);
		}

		// ---------------------------------------------------------------------
		// Saved presets (PluginPresets-backed) -- the player's own tweaks,
		// named and kept apart from the built-in kPresets above. One "Movement"
		// group covers every row, GAS and raw, in kAttrs/kRaws index order
		// (GetLiveMovementFields/ApplyMovementFields must stay in that same
		// order -- PluginPresets::Store::Get matches by key, not position, but both
		// sides building the same array shape keeps this simple).
		// ---------------------------------------------------------------------

		constexpr const char* kMovementPresetGroup = "Movement";
		// The last field of a saved preset is the schema marker, so the count is one
		// past the rows.
		constexpr int kMovementFieldCount = static_cast<int>(kAttrCount) + static_cast<int>(kRawCount) + 1;

		// Which build wrote the saved values. Builds before 1 wrote no marker and
		// copied Move Speed into the Walk row as well (see IsCascadedCopy); builds
		// before 2 did the same for Sprint, Crouch and Aiming. The session file holds
		// it under kSchemaConfigKey, a saved preset as a field.
		constexpr float       kMovementSchema  = 2.0f;
		constexpr const char* kSchemaConfigKey = "playerMovement.schema";
		constexpr const char* kSchemaPresetKey = "schema";

		PluginPresets::RowState s_movementPresetRow;

		// A row an older build copied Move Speed into, and the first schema that no
		// longer does.
		struct CascadedRow
		{
			int   raw;
			float fixedIn;
		};
		const CascadedRow kCascadedRows[] = {
			{ kRawNormalSpeed, 1.0f }, { kRawSprintSpeed, 2.0f }, { kRawCrouchSpeed, 2.0f }, { kRawADSSpeed, 2.0f }
		};

		// What the selected saved preset itself stores under key, or nothing when it
		// has no such line: Get leaves a missing key at the seeded live value, so the
		// fields handed to ApplyMovementFields cannot tell. Only the saved presets
		// row applies a saved preset, with its selection already set.
		std::optional<float> StoredPresetValue(const char* key)
		{
			PluginPresets::Field probe{ key, std::nanf("") };
			g_presets.Get(kMovementPresetGroup, s_movementPresetRow.selected, &probe, 1);
			if (std::isnan(probe.value)) return std::nullopt;
			return probe.value;
		}

		// kAttrs[kAttrSprintSpeed].key and kRaws[kRawSprintSpeed].key are both
		// the bare string "sprintSpeed" (the GAS multiplier and the raw
		// movement-component speed happen to share a name) -- PluginPresets
		// keys fields by string, so two Field entries with the same key would
		// make Load() resolve both to whichever one appears first in the
		// stored preset, silently overwriting the other on every load. Only
		// the preset-facing key needs to change here; config persistence
		// (AttrConfigKey/RawConfigKey below) still uses kRaws[r].key as-is.
		const char* MovementRawPresetKey(int r)
		{
			return (r == kRawSprintSpeed) ? "sprintSpeedRaw" : kRaws[r].key;
		}

		void GetLiveMovementFields(PluginPresets::Field* out)
		{
			for (int a = 0; a < kAttrCount; ++a)
				out[a] = { kAttrs[a].key, g_attrValues[a].load() };
			for (int r = 0; r < kRawCount; ++r)
				out[kAttrCount + r] = { MovementRawPresetKey(r), g_rawValues[r].load() };
			out[kMovementFieldCount - 1] = { kSchemaPresetKey, kMovementSchema };
		}

		void ApplyMovementFields(const PluginPresets::Field* fields, int count)
		{
			for (int a = 0; a < kAttrCount && a < count; ++a)
			{
				g_attrValues[a].store(fields[a].value);
				Session().Set(AttrConfigKey(kAttrs[a].key), fields[a].value);
			}
			// A preset saved by an older build holds the copies of Move Speed too.
			const float schema = StoredPresetValue(kSchemaPresetKey).value_or(0.0f);
			for (int r = 0; r < kRawCount && (kAttrCount + r) < count; ++r)
			{
				float value = fields[kAttrCount + r].value;
				for (const CascadedRow& row : kCascadedRows)
					if (row.raw == r && BetterCheats::OwesCascadedCopyDrop(StoredPresetValue(MovementRawPresetKey(r)),
					                                                       fields[kAttrMoveSpeed].value, schema, row.fixedIn))
						value = 1.0f;
				StoreRaw(r, value);
			}
			LOG_INFO("Movement: applied a saved preset.");
		}

		bool IsBuiltinMovementName(const char* name)
		{
			for (int i = 0; i < kPresetCount; ++i)
				if (strcmp(kPresets[i].label, name) == 0) return true;
			return false;
		}

		// True only if every field the preset touches matches AND every field
		// it doesn't touch is still at its own default -- a hand-tweaked mix
		// that happens to overlap one preset's values isn't that preset.
		bool MatchesBuiltinMovementPreset(const Preset& preset)
		{
			bool touchedAttr[kAttrCount] = {};
			bool touchedRaw[kRawCount]   = {};

			for (const PresetVal& v : preset.vals)
			{
				if (v.attr < 0) break;
				if (std::fabs(g_attrValues[v.attr].load() - v.value) > BetterCheats::kActiveEpsilon) return false;
				touchedAttr[v.attr] = true;
			}
			for (const PresetRaw& r : preset.raws)
			{
				if (r.raw < 0) break;
				if (std::fabs(g_rawValues[r.raw].load() - r.value) > BetterCheats::kActiveEpsilon) return false;
				touchedRaw[r.raw] = true;
			}
			for (int a = 0; a < kAttrCount; ++a)
				if (!touchedAttr[a] && BetterCheats::DiffersFromDefault(g_attrValues[a].load(), kAttrs[a].defaultValue)) return false;
			for (int r = 0; r < kRawCount; ++r)
				if (!touchedRaw[r] && BetterCheats::DiffersFromDefault(g_rawValues[r].load(), 1.0f)) return false;
			return true;
		}

		void ComputeMovementSuggestedBase(char* out, int cap)
		{
			for (int i = 0; i < kPresetCount; ++i)
			{
				if (MatchesBuiltinMovementPreset(kPresets[i]))
				{
					snprintf(out, cap, "%s Custom", kPresets[i].label);
					return;
				}
			}
			snprintf(out, cap, "Custom");
		}

		// One row: label (dimmed at default, + optional disclosure arrow/indent) +
		// live-values readout + joined slider/box + drawn reset button -- see
		// ui_widgets.h's BuildRow, which does the actual drawing.

		void RenderAttrRow(IModLoaderImGui* imgui, int attr, float labelReserve, int depth, bool* openFlag, bool greyed)
		{
			const AttrDef& def = kAttrs[attr];
			// ImGui writes through a plain float*, so the atomic is read into a local
			// and only stored back when the widget actually reports a change.
			float      value  = greyed ? def.defaultValue : g_attrValues[attr].load();
			const bool active = !greyed && IsAttrActive(attr);

			imgui->PushIDInt(attr);
			imgui->TableNextRow(0, 0.0f);

			char changeDesc[24];
			BetterCheats::UI::FormatChangeDesc(changeDesc, sizeof(changeDesc), kAttrModes[attr], value);

			// An untouched Cap or Floor row reads "off": its 1.00 is the row being off, not the
			// game's own limit (stock 10.00 and 0.00).
			const char* format = (kAttrModes[attr] == BetterCheats::ComposedAttribute::Mode::Absolute && !active) ? "off" : def.format;

			BetterCheats::UI::RowSpec spec;
			spec.label       = def.label;
			spec.tooltip     = def.tooltip;
			spec.value       = &value;
			spec.minValue    = def.minValue;
			spec.maxValue    = def.maxValue;
			spec.step        = def.step;
			spec.format      = format;
			spec.resetValue  = def.defaultValue;
			spec.active      = active;
			spec.depth       = depth;
			spec.openFlag    = openFlag;
			spec.padForArrow = true;
			spec.showLive    = true; // always -- no more "Show live values" toggle
			spec.expected    = g_dbgAttrExpected[attr].load();
			spec.game        = g_dbgAttrGame[attr].load();
			spec.composing   = active;
			spec.hasBase     = true;
			spec.base        = g_dbgAttrBase[attr].load();
			spec.unmodified  = g_dbgAttrBuffed[attr].load();
			// Full Base/Mods & buffs/Ours breakdown only for the Multiply rows --
			// Move Speed Cap/Floor are Absolute (see kAttrModes) and don't decompose.
			spec.hasOurs      = kAttrModes[attr] == BetterCheats::ComposedAttribute::Mode::Multiply;
			spec.ours         = spec.hasOurs ? spec.base * (value - 1.0f) : 0.0f;
			spec.changeDesc   = changeDesc;
			spec.tagWord      = "buff";
			spec.baseLabel    = "Base (no LEMs/buffs)";
			spec.labelReserve = labelReserve;
			spec.greyed       = greyed;

			if (BetterCheats::UI::BuildRow(imgui, spec).changed)
			{
				// The "off" format has no '%', so the slider does not round: snap the edit.
				if (kAttrModes[attr] == BetterCheats::ComposedAttribute::Mode::Absolute) value = BetterCheats::SnapToHundredth(value);
				g_attrValues[attr].store(value);
				Session().Set(AttrConfigKey(def.key), value);
				CascadeAttr(attr, value);
			}

			imgui->PopID();
		}

		void RenderRawRow(IModLoaderImGui* imgui, int raw, float labelReserve, int depth, bool* openFlag, bool greyed)
		{
			const RawDef& def = kRaws[raw];
			// ImGui writes through a plain float*, so the atomic is read into a local
			// and only stored back when the widget actually reports a change.
			float      value     = greyed ? 1.0f : g_rawValues[raw].load();
			const bool active    = !greyed && IsRawActive(raw);
			const bool stockRead = greyed || g_characterRead.load();

			imgui->PushIDInt(1000 + raw);
			imgui->TableNextRow(0, 0.0f);

			// Every raw row is a Multiply of the stock value except Max Energy,
			// whose own tag/tooltip is GAS-composed the same way as the kAttrs rows.
			char changeDesc[24];
			BetterCheats::UI::FormatChangeDesc(changeDesc, sizeof(changeDesc), BetterCheats::ComposedAttribute::Mode::Multiply, value);

			BetterCheats::UI::RowSpec spec;
			spec.label         = def.label;
			spec.tooltip       = def.tooltip;
			spec.value         = &value;
			spec.minValue      = def.minValue;
			spec.maxValue      = def.maxValue;
			spec.step          = 0.05f;
			spec.format        = "%.2fx";
			spec.resetValue    = 1.0f;
			spec.active        = active;
			spec.disableSlider = !stockRead;
			spec.depth         = depth;
			spec.openFlag      = openFlag;
			spec.padForArrow   = true;
			spec.showLive      = true; // always -- no more "Show live values" toggle
			spec.expected      = g_dbgRawExpected[raw].load();
			spec.game          = g_dbgRawGame[raw].load();
			spec.composing     = active;
			// Max Energy is the one raw row backed by a real GAS attribute --
			// stock-driven rows have no BaseValue, so `unmodified` is the
			// stock value and no Base line/tag ever applies to them.
			spec.hasBase    = (raw == kRawMaxEnergy);
			spec.base       = g_dbgRawBase[raw].load();
			spec.unmodified = (raw == kRawMaxEnergy) ? g_dbgRawBuffed[raw].load() : g_rawStock[raw].load();
			// Max Energy is the one raw row that's actually GAS-composed
			// (Multiply, real BaseValue) -- see the Tick-side comment above.
			spec.hasOurs      = spec.hasBase;
			spec.ours         = spec.hasOurs ? spec.base * (value - 1.0f) : 0.0f;
			spec.changeDesc   = changeDesc;
			spec.tagWord      = "buff";
			spec.baseLabel    = "Base (no LEMs/buffs)";
			spec.labelReserve = labelReserve;
			spec.greyed       = greyed;
			spec.resetTooltip = "Put the game's stock value back (turns this row off).";

			const BetterCheats::UI::RowResult result = BuildRow(imgui, spec);
			if (result.changed)
			{
				StoreRaw(raw, value);
			}

			imgui->PopID();
		}

		// Tuning rows. Where a headline control has finer detail behind it, that
		// control carries a disclosure arrow and its advanced rows sit indented
		// underneath -- so Move Speed is one row until you ask it for the individual
		// gaits, friction and acceleration.
		enum RowKind : int
		{
			RowAttr = 0,
			RowRaw  = 1
		};

		enum OpenId : int
		{
			kOpenMoveSpeed = 0,
			kOpenAccel,
			kOpenJump,
			kOpenDoubleJump,
			kOpenDodge,
			kOpenStamina,
			kOpenSlide,
			kOpenZipline,
			kOpenCount
		};
		bool g_rowOpen[kOpenCount] = {};

		struct ChildRef
		{
			int kind;
			int index;
		};
		struct TuneRow
		{
			int             kind;
			int             index;
			const ChildRef* kids;
			int             kidCount;
			int             openId;
		};
		struct TuneGroup
		{
			const char*    title;
			const char*    tableId;
			const TuneRow* rows;
			int            count;
		};

		// Children sit with the control they are bound to, not with the system that
		// happens to own the underlying field. An action's energy cost belongs with the
		// action (you tune a dash as one thing); only the shared pool lives under stamina.
		// Air control and air friction go with dash because that is what they change the
		// feel of in practice.
		const ChildRef kKidsMoveSpeed[] = {
			{ RowRaw, kRawNormalSpeed },
			{ RowRaw, kRawSprintSpeed },
			{ RowRaw, kRawCrouchSpeed },
			{ RowRaw, kRawADSSpeed },
		};
		const ChildRef kKidsAccel[] = {
			{ RowRaw, kRawMaxAccel },
			{ RowRaw, kRawSprintRamp },
			{ RowRaw, kRawGroundFriction },
			{ RowRaw, kRawBrakingWalk },
		};
		const ChildRef kKidsJump[] = {
			{ RowRaw, kRawJumpZ }, { RowRaw, kRawGravity }, { RowRaw, kRawCoyote }, { RowRaw, kRawStepHeight }, { RowRaw, kRawJumpEnergy },
		};
		const ChildRef kKidsDoubleJump[] = {
			{ RowRaw, kRawDoubleJumpEnergy },
		};
		const ChildRef kKidsDodge[] = {
			{ RowRaw, kRawDashDistance }, { RowRaw, kRawDashDuration }, { RowRaw, kRawDashCooldown }, { RowRaw, kRawDashEnergy },
			{ RowRaw, kRawAirDashes },    { RowRaw, kRawAirControl },   { RowRaw, kRawAirFriction },
		};
		const ChildRef kKidsStamina[] = {
			{ RowRaw, kRawRegenRate },
			{ RowRaw, kRawRegenDelay },
			{ RowRaw, kRawSprintDrain },
			{ RowRaw, kRawMaxEnergy },
		};
		const ChildRef kKidsSlide[] = {
			{ RowRaw, kRawSlideMaxSpeed },
			{ RowRaw, kRawSlideImpulse },
			{ RowRaw, kRawSlideGravity },
			{ RowRaw, kRawSlideFriction },
		};
		const ChildRef kKidsZipline[] = {
			{ RowRaw, kRawZipSpeed },
			{ RowRaw, kRawZipAccel },
		};

#define KIDS(a) a, static_cast<int>(sizeof(a) / sizeof(a[0]))

		const TuneRow kRowsSpeed[] = {
			{ RowAttr, kAttrMoveSpeed, KIDS(kKidsMoveSpeed), kOpenMoveSpeed },
			{ RowRaw, kRawAccel, KIDS(kKidsAccel), kOpenAccel },
			{ RowAttr, kAttrMoveSpeedMax, nullptr, 0, -1 },
			{ RowAttr, kAttrMoveSpeedMin, nullptr, 0, -1 },
			{ RowAttr, kAttrSprintSpeed, nullptr, 0, -1 },
		};

		const TuneRow kRowsJump[] = {
			{ RowAttr, kAttrJumpHeight, KIDS(kKidsJump), kOpenJump },
			{ RowAttr, kAttrDoubleJumpCost, KIDS(kKidsDoubleJump), kOpenDoubleJump },
			{ RowAttr, kAttrDodgeCost, KIDS(kKidsDodge), kOpenDodge },
		};

		const TuneRow kRowsStamina[] = {
			{ RowAttr, kAttrStaminaRegen, KIDS(kKidsStamina), kOpenStamina },
			{ RowAttr, kAttrSlideStaminaRegen, KIDS(kKidsSlide), kOpenSlide },
			{ RowAttr, kAttrZiplineSpeed, KIDS(kKidsZipline), kOpenZipline },
			{ RowAttr, kAttrFallDamage, nullptr, 0, -1 },
		};

		const TuneGroup kTuneGroups[] = {
			{ "Speed", "##tg_speed", KIDS(kRowsSpeed) },
			{ "Jump & Dodge", "##tg_jump", KIDS(kRowsJump) },
			{ "Stamina & Survival", "##tg_stamina", KIDS(kRowsStamina) },
		};
#undef KIDS
		constexpr int kTuneGroupCount = static_cast<int>(sizeof(kTuneGroups) / sizeof(kTuneGroups[0]));

		void RenderTuneGroups(IModLoaderImGui* imgui, bool greyed)
		{
			if (!greyed && !g_characterRead.load())
				imgui->TextDisabled("Advanced rows stay greyed until the game's stock values are read - load a save.");

			// Widest label across both row kinds decides where the live-values
			// readout starts, so every row's readout lines up across every group.
			// +2 extra levels (on top of the base 1x): arrow button + one indent
			// step, the deepest a child row ever sits.
			const float labelReserve =
				(std::max)(BetterCheats::UI::PrescanLabelWidth(
							   imgui, kAttrCount, [](int a) { return kAttrs[a].label; }, 2),
				           BetterCheats::UI::PrescanLabelWidth(imgui, kRawCount, [](int r) { return kRaws[r].label; }, 2));
			const float readoutColumnWidth = BetterCheats::UI::GetReadoutColumnWidth(imgui, labelReserve);

			for (int g = 0; g < kTuneGroupCount; ++g)
			{
				const TuneGroup& grp = kTuneGroups[g];

				imgui->Spacing();
				imgui->SeparatorText(grp.title);
				imgui->Spacing();

				if (!imgui->BeginTable(grp.tableId, 3, kTableFlags)) continue;

				// Fixed, not stretched -- see player_weapons.cpp's identical table
				// for why (must fit the readout, and the slider has slack to give
				// up now that it's capped).
				imgui->TableSetupColumn("Attribute", BetterCheats::UI::kColumnWidthFixed, readoutColumnWidth);
				imgui->TableSetupColumn("Value", 0, 0.54f);
				imgui->TableSetupColumn("", 0, 0.10f);

				for (int r = 0; r < grp.count; ++r)
				{
					const TuneRow& row      = grp.rows[r];
					bool*          openFlag = (row.openId >= 0) ? &g_rowOpen[row.openId] : nullptr;

					if (row.kind == RowAttr)
						RenderAttrRow(imgui, row.index, labelReserve, 0, openFlag, greyed);
					else
						RenderRawRow(imgui, row.index, labelReserve, 0, openFlag, greyed);

					if (!openFlag || !*openFlag) continue;

					for (int k = 0; k < row.kidCount; ++k)
					{
						if (row.kids[k].kind == RowAttr)
							RenderAttrRow(imgui, row.kids[k].index, labelReserve, 1, nullptr, greyed);
						else
							RenderRawRow(imgui, row.kids[k].index, labelReserve, 1, nullptr, greyed);
					}
				}

				imgui->EndTable();
			}
		}

	}

	namespace
	{
		class MovementModule final : public Module
		{
		public:
			const char* Name() const override { return "Movement"; }

			bool ResolveRows(IPluginHookScanner* scanner, IPluginSelf* self) override
			{
				return BetterCheats::Fields::ResolveMovement(self, scanner);
			}

			void Init(ModuleHost& host) override;
			void OnDisabled() override
			{
				ReleaseValues();
				g_store.Commit(true);
			}
			void Tick(float deltaSeconds) override;
			void ApplySaved() override;
			void ForgetWorld() override;
			void ForgetWish() override { g_noClipWanted.store(false); }
			void Render(IModLoaderImGui* imgui, bool greyed) override;
			void Shutdown() override;

		private:
			friend class MovementOps;

			void RenderControls(IModLoaderImGui* imgui, bool greyed);

			// Puts back what no-clip and the attribute overrides changed, and writes the
			// stock values back into the raw component and actor fields, without
			// unregistering anything. Shutdown ends with it, and OnDisabled calls it.
			// False when a step threw: the undo list then still holds what it could not put back.
			bool ReleaseValues();
		};
	}

#ifdef BETTERCHEATS_DEV_LOGS
	void SetPretendStandalone(bool wants)
	{
		g_pretendWants.store(wants);
		g_pretendPending.store(true);
	}

	bool PretendStandalone()
	{
		return g_pretendWants.load();
	}
#endif

	Module& Instance()
	{
		static MovementModule module;
		return module;
	}

	void MovementModule::Init(ModuleHost& host)
	{
		g_host.store(&host);

		g_loader.self   = host.Self();
		g_failureLogged = false;
		g_record.Open("Movement");
		g_section.SetRecord(g_record.Get());
		g_section.Init();

		ModuleSetup::InitStore<MovementImport::GlobalPaths>(host, g_store, g_presets, "BestMovement-Presets.ini",
		                                                    [](const MovementImport::GlobalPaths& paths, const MovementImport::LogFn& log)
		                                                    { return MovementImport::ImportPresets(paths, log); });

		// Seed before the panel or the tick is registered. Left to the lazy callers, Tick
		// and RenderImGui can race the once-check and one of them reads zeroed values.
		EnsureAttrDefaults();
		EnsureRawDefaults();

		IPluginSelf* self = host.Self();
		if (!self || !self->hooks || !self->hooks->Input) return;

		{
			std::lock_guard<std::mutex> lock(g_keyMutex);
			snprintf(g_noClipKey, sizeof(g_noClipKey), "%s", host.NoClipKey());
		}

		char combo[64];
		ReadNoClipKey(combo, sizeof(combo));

		self->hooks->Input->RegisterKeybindByName(combo, EModKeyEvent::Pressed, &OnNoClipKeyPressed);
	}

	void MovementModule::Shutdown()
	{
		ModuleHost*  host = g_host.exchange(nullptr);
		IPluginSelf* self = host ? host->Self() : nullptr;
		if (self && self->hooks && self->hooks->Input)
		{
			char combo[64];
			ReadNoClipKey(combo, sizeof(combo));

			if (combo[0]) self->hooks->Input->UnregisterKeybindByName(combo, EModKeyEvent::Pressed, &OnNoClipKeyPressed);
		}

		// PluginShutdown has already run the section's shutdown plan (ShutdownAll): the undo list, the
		// record and, off the game thread, only the saves. What is left is this module's own.
		ForgetWish();
		g_store.Shutdown();
	}

	void MovementModule::ForgetWorld()
	{
		g_store.StartUnsaved();
		g_ops.DropMemory();
		g_characterRead.store(false);
		g_composedCharacter = nullptr; // the next pawn gets its saved pairs checked, even at the same address
		g_noClipWanted.store(false);
	}

	bool MovementModule::ReleaseValues()
	{
		bool clean = true;

		// Leaving a character permanently non-colliding would outlive the plugin,
		// so put it back, unless it is gone or another character has replaced it.
		try
		{
			SDK::ACrCharacterPlayerBase* character = GetLocalCharacter();

			SDK::ACrCharacterPlayerBase* altered = AlteredCharacter();
			if (g_active && altered && (!character || character == altered)) Disable(altered);
		}
		catch (...)
		{
			clean = false;
		}

		// Everything the rows changed (attributes and raw fields) goes back through the undo
		// list. It finds each value through the object that holds it, so a pawn that was
		// replaced since is simply dropped. A throw above does not skip it, and a throw here
		// leaves the entries in place for the section to report.
		try
		{
			g_undo.UndoAll();
			for (int a = 0; a < kAttrCount; ++a)
				g_composedAttrs[a].Forget();
			g_composedMaxEnergy.Forget();
		}
		catch (...)
		{
			clean = false;
		}

		ForgetAltered();
		return clean;
	}

	Handover::SectionHandover& Section()
	{
		return g_section;
	}

	void AdvertiseHandover()
	{
		g_record.Open("Movement");
		if (Handover::Record* record = g_record.Get()) Handover::InitBuiltIn(*record);
	}

	void TickHandover()
	{
#ifdef BETTERCHEATS_DEV_LOGS
		if (g_pretendPending.exchange(false))
			if (Handover::Record* record = g_record.Get())
				Handover::PublishStandalone(*record,
				                            g_pretendWants.load() ? Handover::StandaloneState::Wants : Handover::StandaloneState::Absent);
#endif

		g_section.Tick();
		if (g_section.Failed() && !g_failureLogged)
		{
			g_failureLogged = true;
			LOG_WARN("Movement: handover step %d failed; the section does nothing more this run.",
			         static_cast<int>(g_section.FailedStep()));
		}
	}

	void MovementModule::Tick(float /*deltaSeconds*/)
	{
		BetterCheats::RecordGameThread();

		// A failed section does nothing more this run (TickHandover logs it once).
		if (!g_section.Owns() || g_section.Failed()) return;

		ModuleHost* host = g_host.load();
		if (!host) return;
		ModuleServerLink* link = host->ServerLink();

		SyncSession(*host);
		g_store.Commit();

		EnsureAttrDefaults();
		EnsureRawDefaults();

		try
		{
			SDK::ACrCharacterPlayerBase* character = GetLocalCharacter();

			// What a server reported was for the pawn of that moment, so another
			// one gets nothing until the server is asked again. Only compared.
			static SDK::ACrCharacterPlayerBase* s_reportedFor = nullptr;
			if (character != s_reportedFor)
			{
				s_reportedFor = character;
				if (link) link->ForgetFlight();
			}

			// Respawn or a world change replaces the pawn. No local character is
			// not enough: the one we altered may come back, still altered.
			if (g_active)
			{
				SDK::ACrCharacterPlayerBase* altered = AlteredCharacter();
				if (!altered || (character && character != altered)) ForgetAltered();
			}

			// Same idea for the composed GAS/Max Energy overrides and the undo list.
			if (!BeginCharacter(character))
			{
				RefreshSnapshot(nullptr);
				return;
			}

			if (!character)
			{
				RefreshSnapshot(nullptr);
				return;
			}

			// While the server runs movement, this game only matches the flight and
			// fly speed it reports. The choice made here is dropped, so flight
			// doesn't start again by itself afterwards, and the saved settings stay
			// as they are.
			const auto server = link ? link->Flight() : std::nullopt;
			if (server) g_noClipWanted.store(false);
			const bool  wanted     = server ? server->fly : g_noClipWanted.load();
			const float multiplier = server ? server->speed : g_flySpeedMultiplier.load();

			if (wanted && !g_active)
				Enable(character);
			else if (!wanted && g_active)
				Disable(character);

			if (g_active) MaintainNoClip(character, multiplier);

			// Independent of no-clip -- these are gameplay-effect re-evaluated
			// attributes, so an active override has to be re-asserted every tick.
			ApplyAttributeOverrides(character);

			// Raw component/actor fields: each row's stock value is in the undo list while the row
			// is on, so the panel can show stock values once a character has been read.
			g_characterRead.store(true);

			ApplyRawOverrides(character);
#ifdef BETTERCHEATS_DEV_LOGS
			LogSpeedState(character);
			LogSpeedSettled(character);
#endif

			RefreshSnapshot(character);
		}
		catch (...)
		{
			LOG_ERROR("Movement: exception while driving no-clip.");
		}
	}

	void MovementModule::ApplySaved()
	{
		if (ModuleHost* host = g_host.load()) SyncSession(*host);
		if (!Session().IsLoaded()) return;

		float speed = Session().Get("playerMovement.flySpeedMultiplier", kDefaultFlySpeedMultiplier);
		if (speed < kMinFlySpeedMultiplier) speed = kMinFlySpeedMultiplier;
		if (speed > kMaxFlySpeedMultiplier) speed = kMaxFlySpeedMultiplier;

		g_flySpeedMultiplier.store(speed);
		g_passThroughWalls.store(Session().Get("playerMovement.passThroughWalls", true));

		EnsureAttrDefaults();
		EnsureRawDefaults();
		for (int a = 0; a < kAttrCount; ++a)
		{
			float value = Session().Get(AttrConfigKey(kAttrs[a].key), kAttrs[a].defaultValue);
			if (value < kAttrs[a].minValue) value = kAttrs[a].minValue;
			if (value > kAttrs[a].maxValue) value = kAttrs[a].maxValue;
			g_attrValues[a].store(value);
		}

		// Values saved by an older build hold copies of Move Speed in the gait rows,
		// which the game applies a second time. Drop each from the file, once, then
		// mark the session as current.
		const float savedSchema = Session().Get(kSchemaConfigKey, 0.0f).get<float>();
		if (savedSchema < kMovementSchema)
		{
			for (const CascadedRow& row : kCascadedRows)
			{
				const std::string    key    = RawConfigKey(kRaws[row.raw].key);
				const nlohmann::json stored = Session().Get(key, nullptr);
				if (BetterCheats::OwesCascadedCopyDrop(stored.is_number() ? std::optional<float>(stored.get<float>()) : std::nullopt,
				                                       g_attrValues[kAttrMoveSpeed].load(), savedSchema, row.fixedIn))
				{
					Session().Remove(key);
					LOG_INFO("Movement: dropped the saved %s copy of Move Speed.", kRaws[row.raw].label);
				}
			}
			Session().Set(kSchemaConfigKey, kMovementSchema);
		}

		// Raw multipliers.
		EnsureRawDefaults();
		for (int r = 0; r < kRawCount; ++r)
		{
			float value = Session().Get(RawConfigKey(kRaws[r].key), 1.0f);
			if (value < kRaws[r].minValue) value = kRaws[r].minValue;
			if (value > kRaws[r].maxValue) value = kRaws[r].maxValue;
			g_rawValues[r].store(value);
		}

		LOG_INFO("Movement: applied saved config for session '%s'.", Session().GetSessionName().c_str());
	}

	bool MovementOps::Enabled()
	{
		ModuleHost* host = g_host.load();
		return host && host->FeatureUsable(Features::Movement);
	}

	bool MovementOps::Supported()
	{
		return Features::Movement.On();
	}

	// The other copy of this module may have written the file since this one last read it.
	bool MovementOps::LoadSettings()
	{
		g_store.ReloadFromDisk();
		Instance().ApplySaved();
		return true;
	}

	// The stock value and the pair of each pair row go to the game and the file inside the write
	// (ApplyUndoRow: stock into the undo list, PairBefore: pair to the file first), so RecordStock,
	// SavePairs and ApplyValues have nothing to do here: the tick applies right after the handover tick.
	bool MovementOps::RestoreFromPairs()
	{
		try
		{
			SDK::ACrCharacterPlayerBase* character = GetLocalCharacter();
			if (!character || Session().Generation() == 0) return true;
			ImportOldRecords();
			ImportOldBaselines(character);
			CheckPairs(character);
			return true;
		}
		catch (...)
		{
			LOG_WARN("Movement: could not check the saved pairs against the character.");
			return false;
		}
	}

	bool MovementOps::UndoList()
	{
		return static_cast<MovementModule&>(Instance()).ReleaseValues();
	}

	bool MovementOps::DropMemory()
	{
		g_undo.Drop();
		for (int a = 0; a < kAttrCount; ++a)
			g_composedAttrs[a].Forget();
		g_composedMaxEnergy.Forget();
		ForgetAltered();
		return true;
	}

	bool MovementOps::SaveSettings()
	{
		g_store.Commit(true);
		return true;
	}

	bool MovementOps::Unmap()
	{
		g_record.Close();
		return true;
	}

	void MovementModule::Render(IModLoaderImGui* imgui, bool greyed)
	{
		Handover::UiState ui;
		g_section.Snapshot(ui);
		if (ui.text[0]) imgui->TextWrapped(ui.text);
		if (g_store.NewerFormat()) imgui->TextWrapped(SessionStore::kNewerFormatText);
		if (ui.greyed) imgui->BeginDisabled(true);
		RenderControls(imgui, greyed);
		if (ui.greyed) imgui->EndDisabled();
	}

	void MovementModule::RenderControls(IModLoaderImGui* imgui, bool greyed)
	{
		ModuleHost*       host = g_host.load();
		ModuleServerLink* link = host ? host->ServerLink() : nullptr;

		// A greyed page draws every control, with no values from the game and
		// none of the saved settings.
		MovementSnapshot snap;
		if (greyed)
		{
			snap.characterFound = true;
			Keybind::CancelCapture();
		}
		else
		{
			if (!g_loggedRender.exchange(true)) LOG_INFO("Movement: live values readout rendering.");

			EnsureAttrDefaults();
			EnsureRawDefaults();

			std::lock_guard<std::mutex> lock(g_snapshotMutex);
			snap = g_snapshot;
		}

		imgui->TextDisabled("Multipliers apply to your base stats. LEMs and game buffs still add on top.");

		imgui->SeparatorText("Fly / No-Clip Movement");

		if (!snap.characterFound)
		{
			imgui->TextDisabled("Player character not found -- load into a game session.");
			return;
		}

		char currentKey[64] = "-";
		if (!greyed) ReadNoClipKey(currentKey, sizeof(currentKey));

		const auto server = greyed || !link ? std::nullopt : link->Flight();

		// Fly Speed while the server runs it: the value being dragged, asked for
		// once when it is let go. Render thread only.
		static std::optional<std::pair<float, uint32_t>> s_speedEdit; // value, connection
		if (!server) s_speedEdit.reset();

		bool  noClip = !greyed && (server ? server->fly : g_noClipWanted.load());
		bool  ghost  = !greyed && g_passThroughWalls.load();
		float speed  = greyed        ? kMinFlySpeedMultiplier
		               : !server     ? g_flySpeedMultiplier.load()
		               : s_speedEdit ? s_speedEdit->first
		                             : server->speed;

		if (imgui->BeginTable("##noclip_table", 2, kTableFlags))
		{
			imgui->TableSetupColumn("Option", 0, 0.45f);
			imgui->TableSetupColumn("Value", 0, 0.55f);

			// Row 1: Fly Mode toggle + hotkey picker
			imgui->TableNextRow(0, 0.0f);
			imgui->TableSetColumnIndex(0);
			imgui->Text("Fly Mode Toggle:");
			if (imgui->IsItemHovered()) imgui->SetTooltip("Toggle vertical flight mode. Ascend with Space, descend with Left Ctrl.");

			imgui->TableSetColumnIndex(1);
			if (imgui->Checkbox("Active##noclip", &noClip))
			{
				if (server)
					link->RequestFly(noClip);
				else
					SetNoClipWanted(noClip);
			}

			imgui->SameLine(0.0f, 12.0f);
			imgui->Text("Hotkey:");
			imgui->SameLine(0.0f, 6.0f);
			char pickedKey[64];
			if (Keybind::RenderPicker(imgui, "noclip_key_picker", currentKey, pickedKey, sizeof(pickedKey))) ApplyNoClipKey(pickedKey);

			imgui->SameLine(0.0f, 6.0f);
			if (imgui->SmallButton("Reset##key"))
			{
				Keybind::CancelCapture();
				if (host) ApplyNoClipKey(host->DefaultNoClipKey());
			}

			// Row 2: Pass through walls (clipping)
			imgui->TableNextRow(0, 0.0f);
			imgui->TableSetColumnIndex(0);
			imgui->Text("Pass Through Walls (Clipping)");
			if (imgui->IsItemHovered())
				imgui->SetTooltip("On: Disable capsule collision to fly through terrain & walls.\n"
				                  "Off: Retain collision so you can fly around without clipping through floors.");

			imgui->TableSetColumnIndex(1);
			if (imgui->Checkbox("Enabled##passwalls", &ghost))
			{
				g_passThroughWalls.store(ghost);
				Session().Set("playerMovement.passThroughWalls", ghost);
			}

			// Row 3: Fly Speed
			imgui->TableNextRow(0, 0.0f);
			imgui->TableSetColumnIndex(0);
			imgui->AlignTextToFramePadding();
			imgui->Text("Fly Speed Multiplier");
			imgui->TableSetColumnIndex(1);
			imgui->SetNextItemWidth(BetterCheats::UI::GetSliderWidthCap(imgui));
			const bool speedChanged =
				imgui->SliderFloat("##fly_speed", &speed, kMinFlySpeedMultiplier, kMaxFlySpeedMultiplier, greyed ? "-" : "%.1fx");
			if (server)
			{
				if (speedChanged) s_speedEdit = { speed, link->Connection() };
				if (s_speedEdit && imgui->IsItemDeactivatedAfterEdit() && s_speedEdit->second == link->Connection())
					link->RequestFlySpeed(s_speedEdit->first);
				if (!imgui->IsItemActive()) s_speedEdit.reset();
			}
			else if (speedChanged)
			{
				g_flySpeedMultiplier.store(speed);
				Session().Set("playerMovement.flySpeedMultiplier", speed);
			}

			imgui->EndTable();
		}

		if (server)
		{
			const std::string result = link->LastResult();
			if (!result.empty()) link->Say(imgui, result);
		}

		imgui->Spacing();

		// Flashing Warning Banner when clipping is enabled
		if (ghost)
		{
			ULONGLONG ticks = GetTickCount64();
			bool      flash = ((ticks / 350) % 2) == 0;
			imgui->Spacing();
			if (flash)
			{
				imgui->TextColored(1.0f, 0.25f, 0.25f, 1.0f, "[!] WARNING: CLIPPING / PASS THROUGH WALLS IS ACTIVE!");
				imgui->TextColored(1.0f, 0.85f, 0.2f, 1.0f,
				                   "Disabling Fly mode while below ground geometry will cause you to fall through the world!");
			}
			else
			{
				imgui->TextColored(1.0f, 0.65f, 0.0f, 1.0f, "[!] WARNING: CLIPPING / PASS THROUGH WALLS IS ACTIVE!");
				imgui->TextColored(0.95f, 0.95f, 0.4f, 1.0f,
				                   "Disabling Fly mode while below ground geometry will cause you to fall through the world!");
			}
		}
		else
		{
			imgui->Spacing();
			imgui->TextDisabled("Collision enabled: Safe from falling through terrain when Fly is toggled off.");
		}

		imgui->Spacing();
		char  buffer[220];
		float topCms = snap.baseFlySpeed * speed;
		float topKmh = topCms * 0.036f;
		float topMph = topCms * 0.0223693629f;
		if (greyed)
			snprintf(buffer, sizeof(buffer), "Top speed: -");
		else
			snprintf(buffer, sizeof(buffer), "Top speed: %.1f km/h  (%.1f mph | %.0f cm/s)", topKmh, topMph, topCms);
		imgui->TextDisabled(buffer);

		imgui->Spacing();
		imgui->TextWrapped(
			"Look and move as usual to fly horizontally; hold Space to rise and Left Ctrl to descend. Vertical input is ignored while this menu is open.");

		// ---- attribute presets -------------------------------------------------
		imgui->Spacing();
		imgui->SeparatorText("Presets");
		imgui->TextDisabled("Presets:");
		for (int i = 0; i < kPresetCount; ++i)
		{
			const Preset& preset = kPresets[i];

			imgui->SameLine(0.0f, -1.0f);
			if (imgui->SmallButton(preset.label))
			{
				ApplyPreset(preset);
				s_movementPresetRow.ClearSelection();
			}
			if (imgui->IsItemHovered())
			{
				char tip[512];
				snprintf(tip, sizeof(tip), "%s%s%s", preset.tooltip, preset.credit ? "\n\n" : "", preset.credit ? preset.credit : "");
				imgui->SetTooltip(tip);
			}
		}

		imgui->Spacing();
		if (greyed || !host)
		{
			BetterCheats::UI::UnavailablePresetRow(imgui, "movement_saved_presets", kMovementPresetGroup);
		}
		else
		{
			PluginPresets::Field fields[kMovementFieldCount];
			PluginPresets::RenderSavedRow(imgui, g_presets, "movement_saved_presets", kMovementPresetGroup, fields, kMovementFieldCount,
			                              &GetLiveMovementFields, &ApplyMovementFields, &IsBuiltinMovementName,
			                              &ComputeMovementSuggestedBase, s_movementPresetRow);
		}

		// ---- tuning rows --------------------------------------------------------
		imgui->Spacing();
		imgui->TextDisabled("A value differing from the default is applied. Reset a row to turn it off.");
		imgui->TextDisabled("Rows with an arrow open up the finer controls behind them.");

		{
			char walk[32], horiz[32], jumpZ[32], staCur[32], staMax[32];
			BetterCheats::UI::FormatLiveValue(walk, sizeof(walk), g_dbgMaxWalkSpeed.load());
			BetterCheats::UI::FormatLiveValue(horiz, sizeof(horiz), g_dbgHorizSpeed.load());
			BetterCheats::UI::FormatLiveValue(jumpZ, sizeof(jumpZ), g_dbgJumpZVelocity.load());
			BetterCheats::UI::FormatLiveValue(staCur, sizeof(staCur), g_dbgStaminaCurrent.load());
			BetterCheats::UI::FormatLiveValue(staMax, sizeof(staMax), g_dbgStaminaMax.load());
			if (greyed)
				for (char* out : { walk, horiz, jumpZ, staCur, staMax })
					snprintf(out, sizeof(walk), "-");
			char line[220];
			snprintf(line, sizeof(line), "  live: MaxWalkSpeed %s cm/s   horiz speed %s cm/s   JumpZVelocity %s   stamina %s / %s", walk,
			         horiz, jumpZ, staCur, staMax);
			imgui->TextDisabled(line);
		}

		RenderTuneGroups(imgui, greyed);

		imgui->Spacing();
		if (imgui->SmallButton("Reset all movement attributes")) ResetAllAttrs();

		imgui->Spacing();
		imgui->Separator();
		imgui->TextDisabled("'My Player Enhancements' preset modelled on the pak mod of the same name that Update 2 broke.");
	}
}
