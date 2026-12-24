#pragma once

#include "plugin_interface.h"

#include <cstdint>
#include <optional>
#include <string>

struct PluginMapFeature;

namespace SDK
{
	class AActor;
}

namespace BetterCheats
{
	// The flight and fly speed a server reports for this player.
	struct ServerFlight
	{
		bool  fly   = false;
		float speed = 1.0f;
	};

	// What a module needs from a server the host talks to. Optional: a host with
	// no server link hands out null. Any thread unless noted.
	class ModuleServerLink
	{
	public:
		virtual ~ModuleServerLink() = default;

		// A server is still being asked whether it runs flight: local flight must not start.
		virtual bool Checking() = 0;

		// No value when the server does not run flight; flight and fly speed then work on their own.
		virtual std::optional<ServerFlight> Flight() = 0;

		virtual void RequestFly(bool on) = 0;

		// False when the speed is outside the allowed range; nothing is queued then.
		virtual bool RequestFlySpeed(float speed) = 0;

		// Changes when the connection does, so an edit started on one is not sent on another.
		virtual uint32_t Connection() = 0;

		// The last answer to a flight request, empty for none.
		virtual std::string LastResult() = 0;

		// Draws a server answer in the host's style.
		virtual void Say(IModLoaderImGui* imgui, const std::string& text) = 0;

		// Game thread. The pawn changed: what the server reported may not stand for it.
		virtual void ForgetFlight() = 0;

		// The weapon damage and fire rate rows: the server runs them as one setting
		// for every weapon. A link that does not run weapons owns neither.
		virtual bool ServerOwnsWeaponDamage() { return false; }
		virtual bool ServerOwnsWeaponFireRate() { return false; }

		// Why the server cannot run weapons, or empty when it can.
		virtual std::string WeaponBlocker() { return {}; }

		// True once each time the server's weapon answer changes (`seen` follows it); then
		// damage and rate hold what it reported, each inside its own range, else 1.
		virtual bool WeaponReply(uint64_t& /*seen*/, float /*damageMin*/, float /*damageMax*/, float /*rateMin*/, float /*rateMax*/,
		                         float& /*damage*/, float& /*rate*/)
		{
			return false;
		}

		// The last answer to a weapon request, empty for none.
		virtual std::string WeaponResult() { return {}; }

		virtual void RequestWeapon(float /*damage*/, float /*rate*/) {}
	};

	// Where the host keeps the values a module used to share with it. A module that
	// owns its own stores reads them once, to move what it finds there across; it
	// never writes to these places.
	struct ModuleLegacy
	{
		// The folder holding the host's <session>.json files.
		std::string sessionDir;

		// The host's saved presets file (an INI file).
		std::string presetsFile;
	};

	// Everything a feature module may ask of the plugin that hosts it. The host
	// implements it once; a module includes no other header of the host.
	class ModuleHost
	{
	public:
		virtual ~ModuleHost() = default;

		virtual IPluginSelf* Self() = 0;

		// Any thread. In a gameplay world where cheats are allowed.
		virtual bool MayAct() = 0;

		// Any thread. The loader did not switch this feature off on the running game build.
		virtual bool FeatureUsable(const PluginMapFeature& feature) = 0;

		// Any thread. The host's own menu is open (game keys are not read then).
		virtual bool IsMenuOpen() = 0;

		virtual const char* NoClipKey()                     = 0;
		virtual void        SetNoClipKey(const char* combo) = 0;
		virtual const char* DefaultNoClipKey()              = 0;

		// Game thread. The host's session counter, which changes whenever the host loads or
		// leaves a session and is 0 while none is loaded, and the loaded session's name
		// (empty for one that is not saved). Cheap enough to read every frame; the name is not.
		virtual uint32_t    SessionGeneration() = 0;
		virtual std::string SessionName()       = 0;

		// Where the host kept this module's values before the module kept its own.
		virtual ModuleLegacy Legacy() = 0;

		// Null when the host has no server link.
		virtual ModuleServerLink* ServerLink() = 0;

		// Game thread, every tick the weapon probe runs: refreshes what the enemy health
		// reads need. Runs whether or not the host's enemy section is on.
		virtual void PrepareEnemyHealthReads(float /*deltaSeconds*/) {}

		// Game thread. The Mass health of an enemy actor, false when it has none.
		virtual bool TryReadEnemyMassHealth(SDK::AActor* /*actor*/, float& /*health*/) { return false; }

		// Address of the game's AddNewItem function, 0 when it is not resolved.
		virtual uintptr_t AddNewItem() { return 0; }
	};
}
