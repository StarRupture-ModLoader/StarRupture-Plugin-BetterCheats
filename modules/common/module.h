#pragma once

#include "plugin_interface.h"

namespace BetterCheats
{
	class ModuleHost;

	// A feature the host can switch on and off while the game runs. The host calls
	// these on the game thread unless a line says otherwise, and in the order below
	// for one run: ResolveRows (before PluginInit, scanner window), Init, then per
	// tick OnEnabled/OnDisabled on a change of the on/off state followed by Tick,
	// and Shutdown last.
	class Module
	{
	public:
		virtual ~Module() = default;

		virtual const char* Name() const = 0;

		// OnPluginLoadHooks: ask the loader for every row this module reads.
		virtual bool ResolveRows(IPluginHookScanner* scanner, IPluginSelf* self) = 0;

		// PluginInit: register keybinds. The host outlives the module's use of it.
		virtual void Init(ModuleHost& host) = 0;

		// The module was switched off while the game runs: put back what it changed.
		virtual void OnDisabled() = 0;

		// Switched on again: nothing to do for a module that only acts in Tick.
		virtual void OnEnabled() {}

		virtual void Tick(float deltaSeconds) = 0;

		// A new session's values were loaded: apply what the module persists.
		virtual void ApplySaved() = 0;

		// A world ended: drop every record of what was written to its objects.
		virtual void ForgetWorld() = 0;

		// The module was switched off or the gate shut: drop choices a release keeps.
		virtual void ForgetWish() {}

		// Render thread.
		virtual void Render(IModLoaderImGui* imgui, bool greyed) = 0;

		// Unregister keybinds, restore what was changed; the host is not used after.
		virtual void Shutdown() = 0;
	};
}
