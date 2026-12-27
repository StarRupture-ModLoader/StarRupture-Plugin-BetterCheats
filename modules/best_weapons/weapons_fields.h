#pragma once

#include "map_field_macros.h"
#include "weapon_shared_fields.h"

#include "Chimera_classes.hpp"

#include <iterator>

// Every game-class member the weapons feature reads or writes and no other feature
// uses, as loader map rows (see map_field_macros.h). The rows it shares with the
// mining, inventory and stats features are in weapon_shared_fields.h.
namespace BetterCheats::Fields
{
	inline auto CrWeaponAttributeSet_ADS_TransitionSpeedModMultiplier = BC_FIELD(UCrWeaponAttributeSet, ADS_TransitionSpeedModMultiplier);
	inline auto CrWeaponAttributeSet_DamageFallOffModMultiplier       = BC_FIELD(UCrWeaponAttributeSet, DamageFallOffModMultiplier);
	inline auto CrWeaponAttributeSet_MaxMagAmmoModOffset              = BC_FIELD(UCrWeaponAttributeSet, MaxMagAmmoModOffset);
	inline auto CrWeaponAttributeSet_PossibleEnemiesHitPerTrace       = BC_FIELD(UCrWeaponAttributeSet, PossibleEnemiesHitPerTrace);
	inline auto CrWeaponAttributeSet_RecoilModMultiplier              = BC_FIELD(UCrWeaponAttributeSet, RecoilModMultiplier);
	inline auto CrWeaponAttributeSet_ReloadSpeedModMultiplier         = BC_FIELD(UCrWeaponAttributeSet, ReloadSpeedModMultiplier);
	inline auto CrWeaponAttributeSet_SpreadModMultiplier              = BC_FIELD(UCrWeaponAttributeSet, SpreadModMultiplier);
	inline auto CrWeaponAttributeSet_SwayModMultiplier                = BC_FIELD(UCrWeaponAttributeSet, SwayModMultiplier);
	inline auto CrCharacterPlayerBase_GrenadeChargeAttributes         = BC_FIELD(ACrCharacterPlayerBase, GrenadeChargeAttributes);
	inline auto CrGrenadeChargeAttributeSet_CurrentGrenadeCharge      = BC_FIELD(UCrGrenadeChargeAttributeSet, CurrentGrenadeCharge);
	inline auto CrGrenadeChargeAttributeSet_MaxGrenadeCharge          = BC_FIELD(UCrGrenadeChargeAttributeSet, MaxGrenadeCharge);
	inline auto CrGrenadeChargeAttributeSet_MinGrenadeCharge          = BC_FIELD(UCrGrenadeChargeAttributeSet, MinGrenadeCharge);
	inline auto AuWeaponItemDataBase_BaseMagazine                     = BC_FIELD(UAuWeaponItemDataBase, BaseMagazine);
	inline auto AuWeaponItemDataBase_BaseDamageFalloff                = BC_FIELD(UAuWeaponItemDataBase, BaseDamageFalloff);
	inline auto AuWeaponItemDataBase_ReloadTime                       = BC_FIELD(UAuWeaponItemDataBase, ReloadTime);
	inline auto AuWeaponItemDataBase_Spread                           = BC_FIELD(UAuWeaponItemDataBase, Spread);
	inline auto AuWeaponItemDataBase_AimCameraSpeed                   = BC_FIELD(UAuWeaponItemDataBase, AimCameraSpeed);
	inline auto AuWeaponItemDataBase_RequiredItem                     = BC_FIELD(UAuWeaponItemDataBase, RequiredItem);
	inline auto AuWeaponItemDataBase_bIsUsingDamageFalloff            = BC_FIELD(UAuWeaponItemDataBase, bIsUsingDamageFalloff);
	inline auto CrWeaponItemDataBase_PossibleEnemiesHitPerTrace       = BC_FIELD(UCrWeaponItemDataBase, PossibleEnemiesHitPerTrace);
	// The ammo item class the weapon fires (protected in the SDK).
	inline auto CrWeaponItemDataBase_AmmoItem = BC_REFLECTED(SDK::UClass*, UCrWeaponItemDataBase, AmmoItem);
#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only: the offset as read from the SDK for build 131596, checked against what
	// the game reflects. The game wins, and the loader logs a difference.
	inline const PluginFieldCandidate kCrWeaponItemDataBase_AmmoItemRows[] = {
		BC_ROW(SDK::UClass*, 131596, 0x1128),
	};
#endif
	inline auto CrGrenadeWeaponItemDataBase_GrenadeThrowCostOfGrenadeCharge =
		BC_FIELD(UCrGrenadeWeaponItemDataBase, GrenadeThrowCostOfGrenadeCharge);
	inline auto CrWeaponModDataAsset_BaseDamageFalloffCurveOverride = BC_FIELD(UCrWeaponModDataAsset, BaseDamageFalloffCurveOverride);

	// FGameplayEffectSpec: the two SetByCaller maps, which Dumper-7 folds into Pad_1D8
	// (name-keyed, then tag-keyed; an FGameplayTag is a single FName, so both share one
	// layout). The grenade throw probe reads them from the engine's struct.
	using SetByCallerMap = UC::TMap<SDK::FName, float>;
	static_assert(sizeof(SetByCallerMap) == 0x50, "TMap layout");

	inline auto GameplayEffectSpec_SetByCallerNameMagnitudes = BC_NATIVE(SetByCallerMap, FGameplayEffectSpec, SetByCallerNameMagnitudes);
	inline const PluginFieldCandidate kGameplayEffectSpec_SetByCallerNameMagnitudesRows[] = {
		BC_ROW(SetByCallerMap, 127004, 0x1D8),
		BC_ROW(SetByCallerMap, 128786, 0x1D8),
		BC_ROW(SetByCallerMap, 130045, 0x1D8),
	};
	inline auto GameplayEffectSpec_SetByCallerTagMagnitudes = BC_NATIVE(SetByCallerMap, FGameplayEffectSpec, SetByCallerTagMagnitudes);
	inline const PluginFieldCandidate kGameplayEffectSpec_SetByCallerTagMagnitudesRows[] = {
		BC_ROW(SetByCallerMap, 127004, 0x228),
		BC_ROW(SetByCallerMap, 128786, 0x228),
		BC_ROW(SetByCallerMap, 130045, 0x228),
	};

	// Asks the loader for every weapons row above. False when any did not resolve;
	// the loader has then recorded the failure and refuses the plugin.
	inline bool ResolveWeapons(IPluginSelf* self, IPluginHookScanner* scanner)
	{
		bool all = PluginMap::ResolveFields(
			scanner, self, CrWeaponAttributeSet_ADS_TransitionSpeedModMultiplier, CrWeaponAttributeSet_DamageFallOffModMultiplier,
			CrWeaponAttributeSet_MaxMagAmmoModOffset, CrWeaponAttributeSet_PossibleEnemiesHitPerTrace,
			CrWeaponAttributeSet_RecoilModMultiplier, CrWeaponAttributeSet_ReloadSpeedModMultiplier,
			CrWeaponAttributeSet_SpreadModMultiplier, CrWeaponAttributeSet_SwayModMultiplier, CrCharacterPlayerBase_GrenadeChargeAttributes,
			CrGrenadeChargeAttributeSet_CurrentGrenadeCharge, CrGrenadeChargeAttributeSet_MaxGrenadeCharge,
			CrGrenadeChargeAttributeSet_MinGrenadeCharge, AuWeaponItemDataBase_BaseMagazine, AuWeaponItemDataBase_BaseDamageFalloff,
			AuWeaponItemDataBase_ReloadTime, AuWeaponItemDataBase_Spread, AuWeaponItemDataBase_AimCameraSpeed,
			AuWeaponItemDataBase_RequiredItem, AuWeaponItemDataBase_bIsUsingDamageFalloff, CrWeaponItemDataBase_PossibleEnemiesHitPerTrace,
			CrGrenadeWeaponItemDataBase_GrenadeThrowCostOfGrenadeCharge, CrWeaponModDataAsset_BaseDamageFalloffCurveOverride);
		all =
			ResolveNative(scanner, self, GameplayEffectSpec_SetByCallerNameMagnitudes, kGameplayEffectSpec_SetByCallerNameMagnitudesRows) &&
			all;
		all = ResolveNative(scanner, self, GameplayEffectSpec_SetByCallerTagMagnitudes, kGameplayEffectSpec_SetByCallerTagMagnitudesRows) &&
		      all;
		// A miss turns off Features::AmmoItem only, so not counted in `all`.
#ifdef BETTERCHEATS_DEV_LOGS
		PluginMap::ResolveField(scanner, self, CrWeaponItemDataBase_AmmoItem, kCrWeaponItemDataBase_AmmoItemRows,
		                        static_cast<uint32_t>(std::size(kCrWeaponItemDataBase_AmmoItemRows)));
#else
		PluginMap::ResolveField(scanner, self, CrWeaponItemDataBase_AmmoItem);
#endif
		return all;
	}
}

namespace BetterCheats::Features
{
	inline PluginMap::Feature Weapons{ "weapons",
	                                   "Weapon and grenade tuning",
	                                   { "UAuItemsComponent::AddNewItem",
		                                 Fields::CrWeaponAttributeSet_ADS_TransitionSpeedModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_DamageFallOffModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_DamageModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_FireRateModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_MaxMagAmmoModOffset.key,
		                                 Fields::CrWeaponAttributeSet_PossibleEnemiesHitPerTrace.key,
		                                 Fields::CrWeaponAttributeSet_RecoilModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_ReloadSpeedModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_SpreadModMultiplier.key,
		                                 Fields::CrWeaponAttributeSet_SwayModMultiplier.key,
		                                 Fields::CrCharacterPlayerBase_InventoryComponent.key,
		                                 Fields::CrCharacterPlayerBase_HiddenInventoryComponent.key,
		                                 Fields::CrCharacterPlayerBase_WeaponSystem.key,
		                                 Fields::CrCharacterPlayerBase_WeaponAttributes.key,
		                                 Fields::CrCharacterPlayerBase_GrenadeChargeAttributes.key,
		                                 Fields::CrCharacterPlayerBase_HealthAttributes.key,
		                                 Fields::CrHealthAttributeSet_CurrentHealth.key,
		                                 Fields::CrHealthAttributeSet_MaxHealth.key,
		                                 Fields::CrGrenadeChargeAttributeSet_CurrentGrenadeCharge.key,
		                                 Fields::CrGrenadeChargeAttributeSet_MaxGrenadeCharge.key,
		                                 Fields::CrGrenadeChargeAttributeSet_MinGrenadeCharge.key,
		                                 Fields::CrAIBase_BaseAttributes.key,
		                                 Fields::CrWeaponComponent_LastEquippedWeaponData.key,
		                                 Fields::AuWeaponItemDataBase_BaseDamage.key,
		                                 Fields::AuWeaponItemDataBase_BaseRange.key,
		                                 Fields::AuWeaponItemDataBase_RoundsPerMinute.key,
		                                 Fields::AuWeaponItemDataBase_BaseMagazine.key,
		                                 Fields::AuWeaponItemDataBase_BaseDamageFalloff.key,
		                                 Fields::AuWeaponItemDataBase_ReloadTime.key,
		                                 Fields::AuWeaponItemDataBase_Spread.key,
		                                 Fields::AuWeaponItemDataBase_AimCameraSpeed.key,
		                                 Fields::AuWeaponItemDataBase_RequiredItem.key,
		                                 Fields::CrWeaponItemDataBase_PossibleEnemiesHitPerTrace.key,
		                                 Fields::CrGrenadeWeaponItemDataBase_GrenadeThrowCostOfGrenadeCharge.key,
		                                 Fields::CrWeaponModDataAsset_BaseDamageFalloffCurveOverride.key,
		                                 Fields::AuWeaponItemDataBase_bIsUsingDamageFalloff.key,
		                                 Fields::MassEnemyCharacterBase_bIsInPool.key,
		                                 Fields::MassEnemyHealthFragment_HP.key,
		                                 Fields::AuAddedItem_Amount.key,
		                                 Fields::AuAddedItem_Size.key } };

	// Keep ammo stocked reads the ammo class a weapon names. A miss turns off that and nothing else:
	// the ammo then comes from RequiredItem, as before.
	inline PluginMap::Feature AmmoItem{ "weapon-ammo-item",
	                                    "Ammo type named by the weapon",
	                                    { Fields::CrWeaponItemDataBase_AmmoItem.key } };

	// Only the log-only grenade damage probe reads these, so a miss turns off that probe and nothing else.
	inline PluginMap::Feature GrenadeProbe{ "grenade-probe",
	                                        "Grenade damage probe (log only)",
	                                        { Fields::GameplayEffectSpec_SetByCallerNameMagnitudes.key,
		                                      Fields::GameplayEffectSpec_SetByCallerTagMagnitudes.key } };
}
