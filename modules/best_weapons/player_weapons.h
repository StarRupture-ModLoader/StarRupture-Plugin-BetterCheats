#pragma once

#include "module.h"

namespace BetterCheats::Panels::Weapons
{
	// The Weapons module: attribute overrides composed onto the equipped weapon's
	// stats every engine tick, the grenade values, auto-restock and the panel.
	Module& Instance();
}
