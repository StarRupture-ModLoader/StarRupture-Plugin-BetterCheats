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
		imgui->TextWrapped("Pretend a standalone copy of a module is loaded and wants the section. It publishes its state "
		                   "to the shared record and shows up as running (version \"dev\") in the plugin registry, so the "
		                   "module hands its section over, and takes it back when the box is cleared.");
		imgui->Spacing();

		bool movement = Movement::PretendStandalone();
		if (imgui->Checkbox("Movement: standalone wants the module", &movement)) Movement::SetPretendStandalone(movement);

		bool weapons = Weapons::PretendStandalone();
		if (imgui->Checkbox("Weapons: standalone wants the module", &weapons)) Weapons::SetPretendStandalone(weapons);
	}
}

#endif // BETTERCHEATS_DEV_BUILD
