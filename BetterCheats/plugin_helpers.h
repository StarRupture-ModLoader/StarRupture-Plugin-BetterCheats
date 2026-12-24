#pragma once

#include "plugin_log.h"
#include "plugin_presets.h"

// Gates the developer-only cheat panel. Set by the "Client Debug" configuration
// (which defines _DEBUG); "Client Release" defines NDEBUG and leaves it off, so
// nothing under this macro reaches a shipped build.
#if defined(_DEBUG)
#define BETTERCHEATS_DEV_BUILD 1
#else
#define BETTERCHEATS_DEV_BUILD 0
#endif

namespace BetterCheats
{
	// The plugin's one saved-presets store; defined in plugin.cpp.
	extern PluginPresets::Store g_presets;
}
