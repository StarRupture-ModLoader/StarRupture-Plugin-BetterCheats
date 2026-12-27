#pragma once

#include "plugin_helpers.h"

#if BETTERCHEATS_DEV_BUILD

namespace BetterCheats::Panels
{
	void RenderDev_CheatManager(IModLoaderImGui* imgui);
}

#elif defined(BETTERCHEATS_DEV_LOGS)

namespace BetterCheats::Panels
{
	void RenderDev_Standalone(IModLoaderImGui* imgui);
}

#endif // BETTERCHEATS_DEV_BUILD
