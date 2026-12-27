#pragma once

#include "module.h"

namespace BetterCheats::Handover
{
	class SectionHandover;
}

namespace BetterCheats::Panels::Movement
{
	// No-clip flight, its keybind and the player movement attribute overrides.
	// One module for the process; the host drives it through Module.
	Module& Instance();

	// BetterCheats's side of this module's handover. TickHandover runs at the top of the engine
	// tick (game thread); the module's own Tick acts only while the section is owned.
	Handover::SectionHandover& Section();
	void                       TickHandover();

#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only: the dev menu's stand-in for a standalone copy. The module publishes the
	// state on its next tick. Nothing in BetterCheats reads it yet.
	void SetPretendStandalone(bool wants);
	bool PretendStandalone();
#endif
}
