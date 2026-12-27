#pragma once

#include "module.h"

namespace BetterCheats::Panels::Movement
{
	// No-clip flight, its keybind and the player movement attribute overrides.
	// One module for the process; the host drives it through Module.
	Module& Instance();

#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only: the dev menu's stand-in for a standalone copy. The module publishes the
	// state on its next tick. Nothing in BetterCheats reads it yet.
	void SetPretendStandalone(bool wants);
	bool PretendStandalone();
#endif
}
