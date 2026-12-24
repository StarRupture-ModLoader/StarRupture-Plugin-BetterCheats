#pragma once

#include "module.h"

namespace BetterCheats::Panels::Movement
{
	// No-clip flight, its keybind and the player movement attribute overrides.
	// One module for the process; the host drives it through Module.
	Module& Instance();
}
