#pragma once

#include "plugin_interface.h"
#include "plugin_presets.h"
#include "session_store.h"

#include <cstdint>
#include <optional>
#include <string>

struct PluginMapFeature;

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

		// Where the module keeps its per-session values and its saved presets.
		virtual SessionStore&         Session() = 0;
		virtual PluginPresets::Store& Presets() = 0;

		// Null when the host has no server link.
		virtual ModuleServerLink* ServerLink() = 0;
	};
}
