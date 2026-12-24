#pragma once

#include "map_field_macros.h"

#include "Chimera_classes.hpp"
#include "MassAIPrototypeEnemyRuntime_classes.hpp"

// The rows the weapon feature shares with other features: the player's weapon,
// inventory and health members, the weapon item data it and mining both read, and
// the enemy health and item-added fragments. The host resolves them (Fields::Resolve);
// a standalone host of the weapons module has to resolve them itself.
namespace BetterCheats::Fields
{
	inline auto CrWeaponAttributeSet_DamageModMultiplier       = BC_FIELD(UCrWeaponAttributeSet, DamageModMultiplier);
	inline auto CrWeaponAttributeSet_FireRateModMultiplier     = BC_FIELD(UCrWeaponAttributeSet, FireRateModMultiplier);
	inline auto CrCharacterPlayerBase_InventoryComponent       = BC_FIELD(ACrCharacterPlayerBase, InventoryComponent);
	inline auto CrCharacterPlayerBase_HiddenInventoryComponent = BC_FIELD(ACrCharacterPlayerBase, HiddenInventoryComponent);
	inline auto CrCharacterPlayerBase_WeaponSystem             = BC_FIELD(ACrCharacterPlayerBase, WeaponSystem);
	inline auto CrCharacterPlayerBase_WeaponAttributes         = BC_FIELD(ACrCharacterPlayerBase, WeaponAttributes);
	inline auto CrCharacterPlayerBase_HealthAttributes         = BC_FIELD(ACrCharacterPlayerBase, HealthAttributes);
	inline auto CrHealthAttributeSet_CurrentHealth             = BC_FIELD(UCrHealthAttributeSet, CurrentHealth);
	inline auto CrHealthAttributeSet_MaxHealth                 = BC_FIELD(UCrHealthAttributeSet, MaxHealth);
	inline auto CrAIBase_BaseAttributes                        = BC_FIELD(ACrAIBase, BaseAttributes);
	inline auto CrWeaponComponent_LastEquippedWeaponData       = BC_FIELD(UCrWeaponComponent, LastEquippedWeaponData);
	inline auto AuWeaponItemDataBase_BaseDamage                = BC_FIELD(UAuWeaponItemDataBase, BaseDamage);
	inline auto AuWeaponItemDataBase_BaseRange                 = BC_FIELD(UAuWeaponItemDataBase, BaseRange);
	inline auto AuWeaponItemDataBase_RoundsPerMinute           = BC_FIELD(UAuWeaponItemDataBase, RoundsPerMinute);
	inline auto MassEnemyCharacterBase_bIsInPool               = BC_FIELD(AMassEnemyCharacterBase, bIsInPool);
	inline auto MassEnemyHealthFragment_HP                     = BC_NATIVE(float, FMassEnemyHealthFragment, HP);
	inline auto AuAddedItem_Amount                             = BC_FIELD(FAuAddedItem, Amount);
	inline auto AuAddedItem_Size                               = SR_SIZE(FAuAddedItem);

	// FMassEnemyHealthFragment: a Mass fragment, not a UObject, so Dumper-7 pads it out as
	// unnamed bytes and HP (the first member) has no name in the SDK. Confirmed from the PDB.

	inline const PluginFieldCandidate kMassEnemyHealthFragment_HPRows[] = {
		BC_ROW(float, 127004, 0x0),
		BC_ROW(float, 128786, 0x0),
		BC_ROW(float, 130045, 0x0),
	};

}
