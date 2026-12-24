#pragma once

#include "map_field_macros.h"

// The player rows more than one feature module reads: the energy attribute set
// and its two values. The host resolves them (Fields::Resolve); a standalone host
// of one of those modules has to resolve them itself.
namespace BetterCheats::Fields
{
	// ACrCharacterPlayerBase and UCrEnergyAttributeSet
	inline auto CrCharacterPlayerBase_EnergyAttributes = BC_FIELD(ACrCharacterPlayerBase, EnergyAttributes);
	inline auto CrEnergyAttributeSet_CurrentEnergy     = BC_FIELD(UCrEnergyAttributeSet, CurrentEnergy);
	inline auto CrEnergyAttributeSet_MaxEnergy         = BC_FIELD(UCrEnergyAttributeSet, MaxEnergy);
}
