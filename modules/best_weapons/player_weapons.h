#pragma once

#include "module.h"

namespace BetterCheats::Handover
{
	class SectionHandover;
}

namespace BetterCheats::Panels::Weapons
{
	// The Weapons module: attribute overrides composed onto the equipped weapon's
	// stats every engine tick, the grenade values, auto-restock and the panel.
	Module& Instance();

	// BetterCheats's side of this module's handover. TickHandover runs at the top of the engine
	// tick (game thread); the module's own Tick acts only while the section is owned.
	Handover::SectionHandover& Section();
	void                       TickHandover();

	// Tells the standalone this BetterCheats knows the handover. Runs in PluginInit before the
	// "disabled" return, so a BetterCheats that is off or has no section here is not taken for an old one.
	void AdvertiseHandover();

#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only: the dev menu's stand-in for a standalone copy. The module publishes the
	// state on its next tick, and the registry answers that the standalone is running.
	void SetPretendStandalone(bool wants);
	bool PretendStandalone();
#endif
}
