#pragma once

#include "module.h"

namespace BetterCheats::Panels::Weapons
{
	// The Weapons module: attribute overrides composed onto the equipped weapon's
	// stats every engine tick, the grenade values, auto-restock and the panel.
	Module& Instance();

#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only: the dev menu's stand-in for a standalone copy. The module publishes the
	// state on its next tick. Nothing in BetterCheats reads it yet.
	void SetPretendStandalone(bool wants);
	bool PretendStandalone();
#endif
}
