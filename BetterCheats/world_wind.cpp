#include "world_wind.h"
#include "plugin_helpers.h"
#include "plugin_config.h"
#include "game_context.h"
#include "map_fields.h"
#include "object_ref.h"
#include "dev_probe.h"
#include "sliced_scan.h"
#include "cdo_retry.h"

#include "Chimera_classes.hpp"
#include "Engine_classes.hpp"

#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace BetterCheats::Panels::Wind
{
	namespace
	{
		// The wind loops the game keeps playing behind its menus. The game drives
		// their volume from weather curves, so the mute is a volume multiplier of
		// zero that is held every tick, not a one-off write the game could undo.
		constexpr const char* kWindSounds[] = { "S_Wind1_Loop",         "S_Wind2_Loop",    "S_Wind3_Loop",
		                                        "S_WindMountain1_Loop", "S_WindWave_Loop", "S_Wind_2d_loop_01_sweetener" };

		// A full pass over GObjects, so it runs when the menu opens and then on an
		// interval, not every frame. Short enough that a loop the game starts while the
		// menu is up is silenced within a second; components are caught whether or not
		// they are playing yet, so only one created and gone inside the interval slips by.
		constexpr float kRescanSeconds = 1.0f;

		// The pass is split over frames: each tick walks GObjects for this long and
		// carries on where it stopped. Half a millisecond plus one clock check leaves
		// room under 1 ms for the commit and the rest of the tick.
		constexpr double kScanBudgetMs = 0.5;

		// How long a closed answer must hold before the volumes go back. The pause
		// flag lags a frame and may blink while the menu moves between screens.
		constexpr float kReleaseDelaySeconds = 0.25f;

		constexpr float kRetryControllerSeconds = 1.0f;
		constexpr float kSilent                 = 0.001f;

		// Written by the config page and the Misc panel, read on the tick.
		std::atomic<bool> g_option{ false };

		struct Muted
		{
			ObjectRef<SDK::UAudioComponent> comp;
			// The last non-zero volume the game had on the component. Written back only
			// if the component still sits at zero, so a value the game set itself in the
			// meantime is never overwritten.
			float gameVolume = 1.0f;
		};

		// Game thread only.
		std::vector<Muted>                      g_muted;
		SlicedScan<ObjectRef<SDK::UAudioComponent>> g_scan;
		bool                                    g_active       = false;
		float                                   g_rescanTimer  = 0.0f;
		float                                   g_releaseTimer = 0.0f;
		ObjectRef<SDK::ACrPlayerControllerBase> g_controller;
		float                                   g_controllerRetry = 0.0f;

		// By asset name alone: the SDK's GetName() on a package returns only its last
		// path segment, so a full-name test for the Ambience folder never matches. The
		// zipline and wind turbine sounds also carry "Wind" but are not listed.
		bool IsWindSound(const SDK::UObject* sound)
		{
			if (!sound) return false;
			const std::string name = sound->GetName();
			for (const char* wind : kWindSounds)
			{
				if (_stricmp(name.c_str(), wind) == 0) return true;
			}
			return false;
		}

		bool Holds(const SDK::UAudioComponent* comp)
		{
			for (const Muted& entry : g_muted)
			{
				if (entry.comp.Get() == comp) return true;
			}
			return false;
		}

		// Matches on the cached UClass* rather than the class name: GetName() on every
		// object in GObjects is what made enemies.cpp's scan stall the frame.
		// One slice of the pass; the muted list changes only when the last slice is done.
		void RescanWind()
		{
			SDK::TUObjectArray* arr        = SDK::UObject::GObjects.GetTypedPtr();
			SDK::UClass*        audioClass = SDK::UAudioComponent::StaticClass();
			if (!arr || !audioClass)
			{
				g_scan.Cancel();
				return;
			}

			constexpr uint32_t kSkip =
				static_cast<uint32_t>(SDK::EObjectFlags::ClassDefaultObject) | static_cast<uint32_t>(SDK::EObjectFlags::ArchetypeObject) |
				static_cast<uint32_t>(SDK::EObjectFlags::BeginDestroyed) | static_cast<uint32_t>(SDK::EObjectFlags::FinishDestroyed) |
				static_cast<uint32_t>(SDK::EObjectFlags::MirroredGarbage);

			auto visit = [&](int i, std::vector<ObjectRef<SDK::UAudioComponent>>& found)
			{
				SDK::UObject* obj = arr->GetByIndex(i);
				if (!obj || obj->Class != audioClass) return;
				if (static_cast<uint32_t>(obj->Flags) & kSkip) return;

				auto*             comp  = static_cast<SDK::UAudioComponent*>(obj);
				SDK::USoundBase** sound = Fields::AudioComponent_Sound.In(comp);
				if (!sound || !IsWindSound(*sound)) return;
				found.emplace_back(comp);
			};

			if (g_scan.Run(arr->Num(), g_cdoLookupGate.world, kScanBudgetMs, visit, &SteadyMs) != SliceState::Done) return;

			// The components are read again here: one the game freed since its slice is gone.
			for (ObjectRef<SDK::UAudioComponent>& ref : g_scan.Take())
			{
				SDK::UAudioComponent* comp = ref.Get();
				if (!comp || Holds(comp)) continue;

				float* volume = Fields::AudioComponent_VolumeMultiplier.In(comp);
				if (!volume) continue;

				Muted entry;
				entry.comp.Set(comp);
				entry.gameVolume = *volume;
				g_muted.push_back(entry);
			}

			BC_DEV_RECORD("scan total ms: wind RescanWind", g_scan.SweepMs());
			BC_DEV_RECORD("scan objects: wind RescanWind", g_scan.SweepVisits());
		}

		// Keeps every wind component silent, and notes any volume the game wrote in
		// between so it can be given back.
		void HoldMuted()
		{
			for (size_t i = 0; i < g_muted.size();)
			{
				SDK::UAudioComponent* comp   = g_muted[i].comp.Get();
				float*                volume = comp ? Fields::AudioComponent_VolumeMultiplier.In(comp) : nullptr;
				if (!volume)
				{
					g_muted.erase(g_muted.begin() + i);
					continue;
				}

				if (std::fabs(*volume) > kSilent)
				{
					g_muted[i].gameVolume = *volume;
					comp->SetVolumeMultiplier(0.0f);
				}
				++i;
			}
		}

		bool ControllerInPauseMenu(float deltaSeconds)
		{
			IPluginSelf* self = GetSelf();
			if (!self) return false;

			SDK::ACrPlayerControllerBase* pc = g_controller.Get();
			if (!pc)
			{
				g_controllerRetry -= deltaSeconds;
				if (g_controllerRetry > 0.0f) return false;
				g_controllerRetry = kRetryControllerSeconds;

				SDK::UWorld* world           = PluginSdkRuntime::GetWorld();
				SDK::UClass* controllerClass = SDK::ACrPlayerControllerBase::StaticClass();
				if (!world || !controllerClass) return false;
				SDK::APlayerController* controller = SDK::UGameplayStatics::GetPlayerController(world, 0);
				if (!controller || !controller->IsA(controllerClass)) return false;
				g_controller.Set(static_cast<SDK::ACrPlayerControllerBase*>(controller));
				pc = g_controller.Get();
			}

			const bool* inMenu = Fields::CrPlayerControllerBase_bReplInPauseMenu.In(self->hooks->ObjectProperties, pc);
			return inMenu && *inMenu;
		}

		// The pause menu or one of its screens is up. The loader's flag drops on some
		// screens the menu opens, so the controller's own flag counts too.
		bool IsPauseMenuUp(float deltaSeconds)
		{
			IPluginSelf* self = GetSelf();
			if (!self) return false;
			if (self->hooks->GameMenu && self->hooks->GameMenu->IsPauseMenuOpen()) return true;
			return ControllerInPauseMenu(deltaSeconds);
		}

		void OnConfigChanged(const char* section, const char* key, const char* /*newValue*/)
		{
			if (section && key && !std::strcmp(section, "Audio") && !std::strcmp(key, "MuteWindInPauseMenu"))
				g_option = BetterCheatsConfig::Config::IsMuteWindInPauseMenuEnabled();
		}

		void OnWorldEndPlay(SDK::UWorld* /*world*/, const char* /*name*/)
		{
			ReleaseValues();
			g_controller.Reset();
			g_controllerRetry = 0.0f;
		}
	}

	void Initialize()
	{
		IPluginSelf* self = GetSelf();
		if (!self) return;

		g_option = BetterCheatsConfig::Config::IsMuteWindInPauseMenuEnabled();
		self->hooks->UI->RegisterOnConfigChanged(self, &OnConfigChanged);
		self->hooks->World->RegisterOnAfterWorldEndPlay(&OnWorldEndPlay);
	}

	void Shutdown()
	{
		IPluginSelf* self = GetSelf();
		if (!self) return;

		self->hooks->UI->UnregisterOnConfigChanged(self, &OnConfigChanged);
		self->hooks->World->UnregisterOnAfterWorldEndPlay(&OnWorldEndPlay);

		// The loader can run shutdown off the game thread (process exit); a component
		// is only touched where the engine allows it.
		if (self->hooks->Engine->IsGameThread())
			ReleaseValues();
		else
			g_muted.clear();
		g_controller.Reset();
	}

	void ReleaseValues()
	{
		for (Muted& entry : g_muted)
		{
			SDK::UAudioComponent* comp   = entry.comp.Get();
			float*                volume = comp ? Fields::AudioComponent_VolumeMultiplier.In(comp) : nullptr;
			if (volume && std::fabs(*volume) <= kSilent && std::fabs(entry.gameVolume) > kSilent)
				comp->SetVolumeMultiplier(entry.gameVolume);
		}
		g_muted.clear();
		g_scan.Cancel();
		g_active = false;
	}

	void Tick(float deltaSeconds)
	{
		const bool inWorld = GameContext::IsInChimeraMain();
		const bool option  = g_option.load();

		if (option && inWorld && IsPauseMenuUp(deltaSeconds))
		{
			g_releaseTimer = kReleaseDelaySeconds;
			if (!g_active)
			{
				g_active      = true;
				g_rescanTimer = 0.0f;
			}

			if (!g_scan.Active()) g_rescanTimer -= deltaSeconds;
			if (g_scan.Active() || g_rescanTimer <= 0.0f)
			{
				if (!g_scan.Active()) g_scan.Begin(g_cdoLookupGate.world);
				try
				{
					BC_DEV_TIMED("scan: wind RescanWind", RescanWind());
				}
				catch (...)
				{
					g_scan.Cancel();
					LOG_WARN("Wind: exception scanning GObjects.");
				}
				if (!g_scan.Active()) g_rescanTimer = kRescanSeconds;
			}
			HoldMuted();
			return;
		}

		if (!g_active) return;

		// Turning the option off, or leaving the world, gives the sound back at once;
		// a menu that merely blinks is held for a moment first.
		if (option && inWorld)
		{
			g_releaseTimer -= deltaSeconds;
			if (g_releaseTimer > 0.0f)
			{
				HoldMuted();
				return;
			}
		}
		ReleaseValues();
	}

	void RenderImGui(IModLoaderImGui* imgui)
	{
		bool enabled = g_option.load();
		if (imgui->Checkbox("Mute wind in the pause menu", &enabled))
		{
			BetterCheatsConfig::Config::SetMuteWindInPauseMenu(enabled);
			g_option = enabled;
		}
		imgui->SetItemTooltip("Silences the wind loops while the pause menu is open. "
		                      "Other sounds and the menu music are not touched.");
	}
}
