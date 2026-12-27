#include "panel_dev.h"

#if BETTERCHEATS_DEV_BUILD

#include "dev_menus.h"

namespace BetterCheats::Panels
{
	void RenderDev_CheatManager(IModLoaderImGui* imgui)
	{
		DevMenus::RenderImGui(imgui);
	}
}

#elif defined(BETTERCHEATS_DEV_LOGS)

#include "../modules/best_movement/player_movement.h"
#include "../modules/best_weapons/player_weapons.h"

namespace BetterCheats::Panels
{
	void RenderDev_Standalone(IModLoaderImGui* imgui)
	{
		imgui->TextWrapped("Pretend a standalone copy of a module is loaded. This only publishes its state to the shared "
		                   "record; BetterCheats itself reads nothing from it yet.");
		imgui->Spacing();

		bool movement = Movement::PretendStandalone();
		if (imgui->Checkbox("Movement: standalone wants the module", &movement)) Movement::SetPretendStandalone(movement);

		bool weapons = Weapons::PretendStandalone();
		if (imgui->Checkbox("Weapons: standalone wants the module", &weapons)) Weapons::SetPretendStandalone(weapons);
	}
}

#endif // BETTERCHEATS_DEV_BUILD
