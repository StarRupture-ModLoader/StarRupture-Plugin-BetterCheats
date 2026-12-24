#pragma once

#include "map_field_macros.h"
#include "player_fields.h"

#include "Chimera_classes.hpp"

// Every game-class member the movement feature reads or writes and no other
// feature uses, as loader map rows (see map_field_macros.h). The energy rows it
// shares with the stats feature are in player_fields.h.
namespace BetterCheats::Fields
{
	inline auto CrCharacterPlayerBase_ADSMoveSpeed                   = BC_FIELD(ACrCharacterPlayerBase, ADSMoveSpeed);
	inline auto CrCharacterPlayerBase_AccelerationAndDeceleration    = BC_FIELD(ACrCharacterPlayerBase, AccelerationAndDeceleration);
	inline auto CrCharacterPlayerBase_CrouchedMoveSpeed              = BC_FIELD(ACrCharacterPlayerBase, CrouchedMoveSpeed);
	inline auto CrCharacterPlayerBase_DoubleJumpEnergyUsage          = BC_FIELD(ACrCharacterPlayerBase, DoubleJumpEnergyUsage);
	inline auto CrCharacterPlayerBase_DurationOfAccelerationToSprint = BC_FIELD(ACrCharacterPlayerBase, DurationOfAccelerationToSprint);
	inline auto CrCharacterPlayerBase_EnergyLoweringMultiplierDuringSprint =
		BC_FIELD(ACrCharacterPlayerBase, EnergyLoweringMultiplierDuringSprint);
	inline auto CrCharacterPlayerBase_NormalEnergyRestorationRate = BC_FIELD(ACrCharacterPlayerBase, NormalEnergyRestorationRate);
	inline auto CrCharacterPlayerBase_NormalMoveSpeed             = BC_FIELD(ACrCharacterPlayerBase, NormalMoveSpeed);
	inline auto CrCharacterPlayerBase_SprintMoveSpeed             = BC_FIELD(ACrCharacterPlayerBase, SprintMoveSpeed);
	inline auto CrCharacterMovementComponent_CoyoteTime           = BC_FIELD(UCrCharacterMovementComponent, CoyoteTime);
	inline auto CrCharacterMovementComponent_DashCooldownSeconds  = BC_FIELD(UCrCharacterMovementComponent, DashCooldownSeconds);
	inline auto CrCharacterMovementComponent_DashDuration         = BC_FIELD(UCrCharacterMovementComponent, DashDuration);
	inline auto CrCharacterMovementComponent_DashEnergyCostBase   = BC_FIELD(UCrCharacterMovementComponent, DashEnergyCostBase);
	inline auto CrCharacterMovementComponent_DefaultZiplineAcceleration =
		BC_FIELD(UCrCharacterMovementComponent, DefaultZiplineAcceleration);
	inline auto CrCharacterMovementComponent_DefaultZiplineSpeed = BC_FIELD(UCrCharacterMovementComponent, DefaultZiplineSpeed);
	inline auto CrCharacterMovementComponent_JumpEnergyCost      = BC_FIELD(UCrCharacterMovementComponent, JumpEnergyCost);
	inline auto CrCharacterMovementComponent_MaxDashDistance     = BC_FIELD(UCrCharacterMovementComponent, MaxDashDistance);
	inline auto CrCharacterMovementComponent_MaxSlideSpeed       = BC_FIELD(UCrCharacterMovementComponent, MaxSlideSpeed);
	inline auto CrCharacterMovementComponent_SlideEnterImpulse   = BC_FIELD(UCrCharacterMovementComponent, SlideEnterImpulse);
	inline auto CrCharacterMovementComponent_SlideFrictionFactor = BC_FIELD(UCrCharacterMovementComponent, SlideFrictionFactor);
	inline auto CrCharacterMovementComponent_SlideGravityForce   = BC_FIELD(UCrCharacterMovementComponent, SlideGravityForce);
	inline auto CrGemAttributeSet_DodgeCostMultiplier            = BC_FIELD(UCrGemAttributeSet, DodgeCostMultiplier);
	inline auto CrGemAttributeSet_DoubleJumpCostMultiplier       = BC_FIELD(UCrGemAttributeSet, DoubleJumpCostMultiplier);
	inline auto CrGemAttributeSet_FallDamageMultiplier           = BC_FIELD(UCrGemAttributeSet, FallDamageMultiplier);
	inline auto CrGemAttributeSet_SlideStaminaRegenMultiplier    = BC_FIELD(UCrGemAttributeSet, SlideStaminaRegenMultiplier);
	inline auto CrGemAttributeSet_StaminaRegenMultiplier         = BC_FIELD(UCrGemAttributeSet, StaminaRegenMultiplier);
	inline auto CrGemAttributeSet_ZiplineSpeedMultiplier         = BC_FIELD(UCrGemAttributeSet, ZiplineSpeedMultiplier);
	inline auto CrMovementAttributeSet_JumpMultiplier            = BC_FIELD(UCrMovementAttributeSet, JumpMultiplier);
	inline auto CrMovementAttributeSet_SprintSpeedMultiplier     = BC_FIELD(UCrMovementAttributeSet, SprintSpeedMultiplier);
	inline auto CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier =
		BC_FIELD(UCrMovementSpeedMultiplierAttributeSet, CurrentMovementSpeedMultiplier);
	inline auto CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier =
		BC_FIELD(UCrMovementSpeedMultiplierAttributeSet, MaxMovementSpeedMultiplier);
	inline auto CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier =
		BC_FIELD(UCrMovementSpeedMultiplierAttributeSet, MinMovementSpeedMultiplier);
	inline auto CrCharacterPlayerBase_GemAttributes      = BC_FIELD(ACrCharacterPlayerBase, GemAttributes);
	inline auto CrCharacterPlayerBase_MovementAttributes = BC_FIELD(ACrCharacterPlayerBase, MovementAttributes);
	inline auto CrCharacterPlayerBase_MovementSpeedMultiplierAttributes =
		BC_FIELD(ACrCharacterPlayerBase, MovementSpeedMultiplierAttributes);
	inline auto CrCharacterPlayerBase_EnergyLogicComponent           = BC_FIELD(ACrCharacterPlayerBase, EnergyLogicComponent);
	inline auto CrCharacterPlayerBase_CrCharacterMovementComponent   = BC_FIELD(ACrCharacterPlayerBase, CrCharacterMovementComponent);
	inline auto CrCharacterMovementComponent_MaxAirDashesToExecute   = BC_FIELD(UCrCharacterMovementComponent, MaxAirDashesToExecute);
	inline auto CrEnergyLogicComponent_DelayBeforeEnergyRegeneration = BC_FIELD(UCrEnergyLogicComponent, DelayBeforeEnergyRegeneration);

	// Asks the loader for every movement row above. False when any did not resolve;
	// the loader has then recorded the failure and refuses the plugin.
	inline bool ResolveMovement(IPluginSelf* self, IPluginHookScanner* scanner)
	{
		return PluginMap::ResolveFields(
			scanner, self, CrCharacterPlayerBase_ADSMoveSpeed, CrCharacterPlayerBase_AccelerationAndDeceleration,
			CrCharacterPlayerBase_CrouchedMoveSpeed, CrCharacterPlayerBase_DoubleJumpEnergyUsage,
			CrCharacterPlayerBase_DurationOfAccelerationToSprint, CrCharacterPlayerBase_EnergyLoweringMultiplierDuringSprint,
			CrCharacterPlayerBase_NormalEnergyRestorationRate, CrCharacterPlayerBase_NormalMoveSpeed, CrCharacterPlayerBase_SprintMoveSpeed,
			CrCharacterMovementComponent_CoyoteTime, CrCharacterMovementComponent_DashCooldownSeconds,
			CrCharacterMovementComponent_DashDuration, CrCharacterMovementComponent_DashEnergyCostBase,
			CrCharacterMovementComponent_DefaultZiplineAcceleration, CrCharacterMovementComponent_DefaultZiplineSpeed,
			CrCharacterMovementComponent_JumpEnergyCost, CrCharacterMovementComponent_MaxDashDistance,
			CrCharacterMovementComponent_MaxSlideSpeed, CrCharacterMovementComponent_SlideEnterImpulse,
			CrCharacterMovementComponent_SlideFrictionFactor, CrCharacterMovementComponent_SlideGravityForce,
			CrGemAttributeSet_DodgeCostMultiplier, CrGemAttributeSet_DoubleJumpCostMultiplier, CrGemAttributeSet_FallDamageMultiplier,
			CrGemAttributeSet_SlideStaminaRegenMultiplier, CrGemAttributeSet_StaminaRegenMultiplier,
			CrGemAttributeSet_ZiplineSpeedMultiplier, CrMovementAttributeSet_JumpMultiplier, CrMovementAttributeSet_SprintSpeedMultiplier,
			CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier,
			CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier,
			CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier, CrCharacterPlayerBase_GemAttributes,
			CrCharacterPlayerBase_MovementAttributes, CrCharacterPlayerBase_MovementSpeedMultiplierAttributes,
			CrCharacterPlayerBase_EnergyLogicComponent, CrCharacterPlayerBase_CrCharacterMovementComponent,
			CrCharacterMovementComponent_MaxAirDashesToExecute, CrEnergyLogicComponent_DelayBeforeEnergyRegeneration);
	}
}

namespace BetterCheats::Features
{
	inline PluginMap::Feature Movement{ "movement",
	                                    "Movement tuning",
	                                    { Fields::CrCharacterPlayerBase_ADSMoveSpeed.key,
		                                  Fields::CrCharacterPlayerBase_AccelerationAndDeceleration.key,
		                                  Fields::CrCharacterPlayerBase_CrouchedMoveSpeed.key,
		                                  Fields::CrCharacterPlayerBase_DoubleJumpEnergyUsage.key,
		                                  Fields::CrCharacterPlayerBase_DurationOfAccelerationToSprint.key,
		                                  Fields::CrCharacterPlayerBase_EnergyLoweringMultiplierDuringSprint.key,
		                                  Fields::CrCharacterPlayerBase_NormalEnergyRestorationRate.key,
		                                  Fields::CrCharacterPlayerBase_NormalMoveSpeed.key,
		                                  Fields::CrCharacterPlayerBase_SprintMoveSpeed.key,
		                                  Fields::CrCharacterMovementComponent_CoyoteTime.key,
		                                  Fields::CrCharacterMovementComponent_DashCooldownSeconds.key,
		                                  Fields::CrCharacterMovementComponent_DashDuration.key,
		                                  Fields::CrCharacterMovementComponent_DashEnergyCostBase.key,
		                                  Fields::CrCharacterMovementComponent_DefaultZiplineAcceleration.key,
		                                  Fields::CrCharacterMovementComponent_DefaultZiplineSpeed.key,
		                                  Fields::CrCharacterMovementComponent_JumpEnergyCost.key,
		                                  Fields::CrCharacterMovementComponent_MaxDashDistance.key,
		                                  Fields::CrCharacterMovementComponent_MaxSlideSpeed.key,
		                                  Fields::CrCharacterMovementComponent_SlideEnterImpulse.key,
		                                  Fields::CrCharacterMovementComponent_SlideFrictionFactor.key,
		                                  Fields::CrCharacterMovementComponent_SlideGravityForce.key,
		                                  Fields::CrGemAttributeSet_DodgeCostMultiplier.key,
		                                  Fields::CrGemAttributeSet_DoubleJumpCostMultiplier.key,
		                                  Fields::CrGemAttributeSet_FallDamageMultiplier.key,
		                                  Fields::CrGemAttributeSet_SlideStaminaRegenMultiplier.key,
		                                  Fields::CrGemAttributeSet_StaminaRegenMultiplier.key,
		                                  Fields::CrGemAttributeSet_ZiplineSpeedMultiplier.key,
		                                  Fields::CrMovementAttributeSet_JumpMultiplier.key,
		                                  Fields::CrMovementAttributeSet_SprintSpeedMultiplier.key,
		                                  Fields::CrMovementSpeedMultiplierAttributeSet_CurrentMovementSpeedMultiplier.key,
		                                  Fields::CrMovementSpeedMultiplierAttributeSet_MaxMovementSpeedMultiplier.key,
		                                  Fields::CrMovementSpeedMultiplierAttributeSet_MinMovementSpeedMultiplier.key,
		                                  Fields::CrCharacterPlayerBase_GemAttributes.key,
		                                  Fields::CrCharacterPlayerBase_MovementAttributes.key,
		                                  Fields::CrCharacterPlayerBase_MovementSpeedMultiplierAttributes.key,
		                                  Fields::CrCharacterPlayerBase_EnergyLogicComponent.key,
		                                  Fields::CrCharacterPlayerBase_CrCharacterMovementComponent.key,
		                                  Fields::CrCharacterPlayerBase_EnergyAttributes.key,
		                                  Fields::CrEnergyAttributeSet_CurrentEnergy.key,
		                                  Fields::CrEnergyAttributeSet_MaxEnergy.key,
		                                  Fields::CrCharacterMovementComponent_MaxAirDashesToExecute.key,
		                                  Fields::CrEnergyLogicComponent_DelayBeforeEnergyRegeneration.key } };
}
