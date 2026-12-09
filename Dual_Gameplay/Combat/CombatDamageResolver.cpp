#include "pch.h"
#include "Combat/CombatDamageResolver.h"
#include "Combat/CombatAudioHelper.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "States/CombatStates.h"
#include "../../External/Engine/Components/DamageDealerComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"
#include <algorithm>
#include <cmath>

namespace HEIN
{
static void ApplyImpulseToActor(Actor* target, const DirectX::SimpleMath::Vector3& impulse, bool apply3DFullVelocity)
{
	if (!target || impulse.LengthSquared() <= 1e-4f) return;

	if (auto* moveComp = target->GetComponent<CharacterMovementComponent>())
	{
		moveComp->ApplyImpulse(impulse);
	}
	else if (auto* rb = target->GetComponent<RigidBodyComponent>())
	{
		const float mass = (rb->GetMass() > 0.0001f) ? rb->GetMass() : 1.0f;
		const DirectX::SimpleMath::Vector3 weightedImpulse = impulse / mass;
		if (apply3DFullVelocity)
		{
			rb->SetVelocity(rb->GetVelocity() + weightedImpulse);
		}
		else
		{
			rb->SetHorizontalVelocity(rb->GetVelocity() + weightedImpulse);
		}
	}
}

static DirectX::SimpleMath::Vector3 ResolveHorizontalHitDirection(
	const CombatHitRequest& request,
	TransformComponent* victimTrans,
	TransformComponent* attackerTrans)
{
	DirectX::SimpleMath::Vector3 dir = DirectX::SimpleMath::Vector3::Zero;
	if (request.hasImpactDir)
	{
		dir = request.impactDir;
		dir.y = 0.0f;
		if (dir.LengthSquared() > 1e-4f)
		{
			dir.Normalize();
			return dir;
		}
	}

	if (victimTrans && attackerTrans)
	{
		dir = victimTrans->GetPosition() - attackerTrans->GetPosition();
		dir.y = 0.0f;
		if (dir.LengthSquared() > 1e-4f)
		{
			dir.Normalize();
			return dir;
		}
	}

	if (attackerTrans)
	{
		dir = attackerTrans->GetForward();
		dir.y = 0.0f;
		if (dir.LengthSquared() > 1e-4f)
		{
			dir.Normalize();
			return dir;
		}
	}

	return DirectX::SimpleMath::Vector3::UnitZ;
}

static void NotifyAttackConfirmed(Actor* attacker)
{
	if (!attacker) return;
	if (auto* attBB = attacker->GetComponent<CombatBlackBoard>())
	{
		attBB->lastAttackHit = true;
	}
	Messenger::Dispatch(attacker->GetID(), Message::DAMAGE_DEALT);
}

static void TriggerTargetStun(Actor* victim, CombatStateMachineComponent* sm, bool changeStateDirectly)
{
	if (!victim) return;
	if (changeStateDirectly && sm)
	{
		sm->ChangeState("Stun", GameConstants::Combat::StunStateTransitionDuration);
		sm->ApplyPendingState();
	}
	Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_HIT_STUN);
}
CombatHitResult CombatDamageResolver::ResolveHit(const CombatHitRequest& request)
{
	CombatHitResult result;
	result.finalDamage = request.baseDamage;

	Actor* victim = request.victim;
	if (!victim)
	{
		result.ignored = true;
		result.shouldCallerApplyDamage = false;
		return result;
	}

	auto* sm = victim->GetComponent<CombatStateMachineComponent>();
	auto* bb = victim->GetComponent<CombatBlackBoard>();
	auto* health = victim->GetComponent<HealthComponent>();

	if (health && health->IsInvincible())
	{
		result.ignored = true;
		result.shouldCallerApplyDamage = false;
		return result;
	}

	if (request.respectBlockCooldown && bb && bb->CanGuard() && bb->blockCooldownTimer > 0.0f)
	{
		result.ignored = true;
		result.shouldCallerApplyDamage = false;
		return result;
	}

	Actor* attacker = request.attacker;
	DamageDealerComponent* dealer = request.dealer;

	// Guard against friendly fire or untargetable actors even from direct hit calls
	const FactionComponent* attackerFaction = attacker ? attacker->GetComponent<FactionComponent>() : nullptr;
	const FactionComponent* victimFaction = victim->GetComponent<FactionComponent>();
	if (victimFaction != nullptr && !victimFaction->IsTargetable())
	{
		result.ignored = true;
		result.shouldCallerApplyDamage = false;
		return result;
	}
	if (attackerFaction != nullptr && attackerFaction->GetHostileMask() != 0u && victimFaction != nullptr)
	{
		if (!attackerFaction->IsHostileTo(victimFaction))
		{
			result.ignored = true;
			result.shouldCallerApplyDamage = false;
			return result;
		}
	}

	auto* attackerSM = attacker ? attacker->GetComponent<CombatStateMachineComponent>() : nullptr;
	auto* attackerBB = attacker ? attacker->GetComponent<CombatBlackBoard>() : nullptr;

	// Apply per-actor damage scale (e.g. beginner sparring) and active Soul Surge bonus on any attacker.
	if (attackerBB)
	{
		result.finalDamage *= std::clamp(attackerBB->outgoingDamageMultiplier, 0.05f, 5.0f);
		if (attackerBB->soulSurgeTimer > 0.0f)
		{
			result.finalDamage *= std::max(1.0f, attackerBB->soulSurgeDamageMultiplier);
		}
	}

	float baseForce = request.knockbackForce;
	if (baseForce <= 0.0f) baseForce = GameConstants::Combat::DefaultKnockbackForce;
	float impulseMagnitude = baseForce;

	bool applyDamage = true;
	bool skipHitStun = !request.triggerStunOnUnblocked;
	bool notifiedAttackerConfirm = false;
	auto notifyAttackerConfirmOnce = [&]()
	{
		if (!notifiedAttackerConfirm)
		{
			notifiedAttackerConfirm = true;
			NotifyAttackConfirmed(attacker);
		}
	};

	const bool victimCanBlockNow = (sm && sm->IsBlocking() && bb && bb->CanGuard());
	if (request.isUnblockable && victimCanBlockNow)
	{
		// Unblockable ground shockwaves break guard immediately and deal full damage
		result.isGuardBroken = true;
		bb->currentStamina = 0.0f;
		bb->isBlockBroken = true;
		bb->isSprintExhausted = true;
		bb->deflectStacks = 0;
		bb->guardCounterWindowTimer = 0.0f;
		bb->staminaRegenTimer = bb->guardBreakDelayTimer;
		skipHitStun = false;
		TriggerTargetStun(victim, sm, true);
		Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_GUARD_BREAK);
		notifyAttackerConfirmOnce();
	}
	else if (request.allowGuard && victimCanBlockNow && !bb->isBlockBroken && bb->currentStamina > 0.0f)
	{
		result.isBlocked = true;
		if (request.respectBlockCooldown)
		{
			bb->blockCooldownTimer = bb->blockCooldownDuration;
		}

		const bool isTierA = request.allowDeflectAndParry &&
			(bb->blockActiveTimer <= bb->parryActiveWindow && bb->parryLockoutTimer <= 0.0f);
		const bool isTierB = request.allowDeflectAndParry && !isTierA && (
			(bb->blockActiveTimer > bb->parryActiveWindow && bb->blockActiveTimer <= bb->partialParryWindow) ||
			(bb->blockActiveTimer <= bb->partialParryWindow && bb->parryLockoutTimer > 0.0f)
		);

		if (isTierA)
		{
			// Spontaneous deflect / perfect parry
			applyDamage = false;
			result.finalDamage = 0.0f;
			result.isParried = true;
			impulseMagnitude = 0.0f;

			bb->currentStamina = std::min(bb->maxStamina, bb->currentStamina + bb->parryStaminaRestore);
			bb->deflectStacks = std::min(bb->maxDeflectStacks, bb->deflectStacks + 1);
			bb->guardCounterWindowTimer = bb->guardCounterWindowDuration;
			bb->parryResetSwapPending = true;
			Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_PERFECT_PARRY);

			if (dealer)
			{
				dealer->SetHitstopFrames(bb->parryHitstopFrames);
			}

			if (attackerBB && attackerBB->UsesMultiParryStagger())
			{
				attackerBB->currentParryCount++;
				attackerBB->parryDecayTimer = attackerBB->parryDecayDelay;

				float maxHp = 100.0f;
				float curHp = 100.0f;
				if (auto* attackerHealth = attacker->GetComponent<HealthComponent>())
				{
					maxHp = attackerHealth->GetMaxHealth();
					curHp = attackerHealth->GetCurrentHealth();
				}
				const float hpPct = (maxHp > 0.0f) ? (curHp / maxHp) : 1.0f;
				const int requiredParries = (hpPct <= attackerBB->phase2HealthThresholdPct)
					? attackerBB->phase2ParriesRequired
					: attackerBB->parriesRequiredForStagger;
				if (attackerBB->currentParryCount >= requiredParries)
				{
					attackerBB->currentParryCount = 0;
					Messenger::Dispatch(attacker->GetID(), GameplayMessage::COMBAT_HIT_STUN);
				}
				else
				{
					notifyAttackerConfirmOnce();
				}
			}
			else if (attacker)
			{
				Messenger::Dispatch(attacker->GetID(), GameplayMessage::COMBAT_HIT_STUN);
			}
		}
		else if (isTierB)
		{
			const float partialStaminaCost = std::max(
				request.minGuardStaminaCost,
				request.baseStaminaDamage * bb->partialParryStaminaMultiplier
			);
			bb->currentStamina -= partialStaminaCost;

			if (bb->currentStamina <= 0.0f)
			{
				// Guard break fallback
				bb->currentStamina = 0.0f;
				bb->isBlockBroken = true;
				bb->isSprintExhausted = true;
				bb->guardCounterWindowTimer = 0.0f;
				bb->deflectStacks = 0;
				bb->staminaRegenTimer = bb->guardBreakDelayTimer;

				result.finalDamage = request.baseDamage * bb->guardBreakChipDamageRatio;
				result.isBlocked = false;
				result.isGuardBroken = true;
				applyDamage = true;
				skipHitStun = false;
				TriggerTargetStun(victim, sm, true);
				Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_GUARD_BREAK);
				impulseMagnitude = baseForce * bb->guardBreakPushbackMultiplier;
			}
			else
			{
				// Distinguish anti-spam parry lockout from a slightly late partial parry.
				const Message::MessageID partialMsg = (bb->parryLockoutTimer > 0.0f)
					? GameplayMessage::COMBAT_PARTIAL_PARRY_LOCKOUT
					: GameplayMessage::COMBAT_PARTIAL_PARRY;
				Messenger::Dispatch(victim->GetID(), partialMsg);

				result.finalDamage = request.baseDamage * bb->partialParryChipDamageRatio;
				if (attackerBB)
				{
					result.finalDamage *= std::clamp(attackerBB->outgoingDamageMultiplier, 0.05f, 5.0f);
				}
				const bool isNonLethalExchange = (attackerBB && (attackerBB->nonLethalCombat || attackerBB->nonLethalOutgoing)) || (bb && bb->nonLethalCombat);
				if (isNonLethalExchange && health && result.finalDamage > 0.0f)
				{
					const float maxAllowed = std::max(0.0f, health->GetCurrentHealth() - 1.0f);
					result.finalDamage = std::min(result.finalDamage, maxAllowed);
				}
				if (health && result.finalDamage > 0.0f)
				{
					health->ApplyDamage(result.finalDamage);
				}
				applyDamage = false;
				skipHitStun = true;
				impulseMagnitude = baseForce * bb->partialParryPushbackMultiplier;
				bb->guardCounterWindowTimer = 0.0f;
				bb->staminaRegenTimer = bb->partialParryRegenDelay;
				notifyAttackerConfirmOnce();
			}
		}
		else
		{
			// Standard guard or guard break
			const float rawStaminaLost = request.baseStaminaDamage * (1.0f - (bb->guardBoost / GameConstants::Combat::GuardPercentDivisor));
			const float staminaLost = std::max(request.minGuardStaminaCost, rawStaminaLost);
			bb->currentStamina -= staminaLost;
			notifyAttackerConfirmOnce();

			if (bb->currentStamina <= 0.0f)
			{
				bb->currentStamina = 0.0f;
				bb->isBlockBroken = true;
				bb->isSprintExhausted = true;
				bb->guardCounterWindowTimer = 0.0f;
				bb->deflectStacks = 0;
				bb->staminaRegenTimer = bb->guardBreakDelayTimer;

				result.finalDamage = request.baseDamage * bb->guardBreakChipDamageRatio;
				result.isBlocked = false;
				result.isGuardBroken = true;
				applyDamage = true;
				skipHitStun = false;
				TriggerTargetStun(victim, sm, true);
				Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_GUARD_BREAK);
				impulseMagnitude = baseForce * bb->guardBreakPushbackMultiplier;
			}
			else
			{
				float chipDamage = request.baseDamage * request.blockedChipMultiplier;
				if (attackerBB)
				{
					chipDamage *= std::clamp(attackerBB->outgoingDamageMultiplier, 0.05f, 5.0f);
				}
				const bool isNonLethalExchange = (attackerBB && (attackerBB->nonLethalCombat || attackerBB->nonLethalOutgoing)) || (bb && bb->nonLethalCombat);
				if (isNonLethalExchange && health && chipDamage > 0.0f)
				{
					const float maxAllowed = std::max(0.0f, health->GetCurrentHealth() - 1.0f);
					chipDamage = std::min(chipDamage, maxAllowed);
				}
				if (chipDamage > 0.0f && health)
				{
					health->ApplyDamage(chipDamage);
				}
				result.finalDamage = chipDamage;
				applyDamage = false;
				skipHitStun = true;
				bb->staminaRegenTimer = bb->blockRegenDelay;

				if (request.isHeavyAttack)
				{
					impulseMagnitude = baseForce * bb->heavyBlockPushbackMultiplier;
					bb->guardCounterWindowTimer = 0.0f;
				}
				else
				{
					impulseMagnitude = baseForce * bb->blockPushbackMultiplier;
					bb->guardCounterWindowTimer = bb->guardCounterWindowDuration;
				}
			}
		}

		bb->consecutiveHitsTaken = 0;
	}

	// Prevent lethal blows below 1 HP when attacker deals non-lethal hits or defender is in non-lethal sparring mode.
	const bool isNonLethalHit = (attackerBB && (attackerBB->nonLethalCombat || attackerBB->nonLethalOutgoing)) || (bb && bb->nonLethalCombat);
	if (isNonLethalHit && applyDamage && health && result.finalDamage > 0.0f)
	{
		const float maxAllowed = std::max(0.0f, health->GetCurrentHealth() - 1.0f);
		result.finalDamage = std::min(result.finalDamage, maxAllowed);
	}
	if (bb && bb->nonLethalCombat && (applyDamage || result.finalDamage > 0.0f))
	{
		bb->practiceRecoveryTimer = bb->practiceAutoHealDelay;
	}

	if (request.applyDamageDirectly && applyDamage)
	{
		if (result.finalDamage > 0.0f && health)
		{
			health->ApplyDamage(result.finalDamage);
		}
		if (!result.isParried)
		{
			notifyAttackerConfirmOnce();
		}
	}

	auto* victimTrans = victim->GetComponent<TransformComponent>();
	auto* attackerTrans = attacker ? attacker->GetComponent<TransformComponent>() : nullptr;
	const DirectX::SimpleMath::Vector3 dir = ResolveHorizontalHitDirection(request, victimTrans, attackerTrans);

	if (request.applyAntiComboBurst && !result.isBlocked && !result.isParried && bb)
	{
		bb->consecutiveHitsTaken++;
		if (bb->consecutiveHitsTaken >= 3)
		{
			// Prevent infinite stunlock on repeated light hits without shoving the attacker out of melee range.
			bb->consecutiveHitsTaken = 0;
			skipHitStun = true;
		}
	}

	if (request.isGuardCounterAttack)
	{
		if (attackerBB && attackerBB->CanGuard())
		{
			impulseMagnitude *= (1.5f + 0.20f * attackerBB->deflectStacks);
			attackerBB->deflectStacks = 0;
		}
		if (dealer)
		{
			const int gcHitstop = attackerBB ? attackerBB->guardCounterHitstopFrames : 9;
			dealer->SetHitstopFrames(gcHitstop);
		}
		Messenger::Dispatch(victim->GetID(), GameplayMessage::COMBAT_HIT_STUN);
		if (attacker)
		{
			Messenger::Dispatch(attacker->GetID(), GameplayMessage::COMBAT_GUARD_COUNTER);
		}
		skipHitStun = false;
	}

	if (attackerSM && dealer && !request.isGuardCounterAttack)
	{
		int stateHitstop = attackerSM->GetCurrentHitstopFrames();
		if (request.isComboFinisher)
		{
			const int finFreeze = attackerBB ? attackerBB->comboFinisherHitstopFrames : 8;
			stateHitstop = std::max(stateHitstop, finFreeze);
		}
		if (result.isParried)
		{
			const int parryFreeze = bb ? bb->parryHitstopFrames : 8;
			stateHitstop = std::max(stateHitstop, parryFreeze);
		}
		dealer->SetHitstopFrames(stateHitstop);
	}

	if (!result.isBlocked && !result.isParried && !result.isGuardBroken && !skipHitStun)
	{
		TriggerTargetStun(victim, sm, request.changeStunStateDirectly);
	}

	if (!result.isBlocked && !result.isParried && !request.isGuardCounterAttack && request.isHeavyAttack)
	{
		impulseMagnitude *= 1.4f;
	}

	if (!result.isParried)
	{
		const DirectX::SimpleMath::Vector3 impulse = request.hasExplicitImpulse
			? request.explicitImpulse
			: (dir * impulseMagnitude);
		ApplyImpulseToActor(victim, impulse, request.hasExplicitImpulse);
	}

	if (auto* particleComp = victim->GetComponent<HEIN::ParticleComponent>())
	{
		DirectX::SimpleMath::Vector3 contactPos = DirectX::SimpleMath::Vector3::Zero;
		if (request.hasImpactPoint)
		{
			contactPos = request.impactPoint;
		}
		else if (dealer && dealer->GetLastContactPoint() != DirectX::SimpleMath::Vector3::Zero)
		{
			contactPos = dealer->GetLastContactPoint();
		}
		else if (victimTrans)
		{
			contactPos = victimTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, particleComp->GetImpactHeightOffset(), 0.0f);
		}

		DirectX::SimpleMath::Vector3 impactNormal = -dir;
		if (dealer && dealer->GetLastContactNormal() != DirectX::SimpleMath::Vector3::Zero)
		{
			impactNormal = -dealer->GetLastContactNormal();
		}

		float vfxIntensity = (request.vfxIntensityOverride > 0.0f) ? request.vfxIntensityOverride : 1.0f;
		if (request.isHeavyAttack || request.isComboFinisher)
		{
			vfxIntensity = std::max(vfxIntensity, 1.45f);
		}
		if (request.isGuardCounterAttack || result.isParried)
		{
			vfxIntensity = std::max(vfxIntensity, 1.65f);
		}

		HEIN::CombatImpactDesc impact;
		impact.contactPoint = contactPos;
		impact.contactNormal = impactNormal;
		impact.intensity = vfxIntensity;

		if (result.isParried)
		{
			impact.impactType = HEIN::CombatImpactType::Parry;
		}
		else if (result.isGuardBroken || (result.isBlocked && bb && bb->currentStamina <= 0.0f))
		{
			impact.impactType = HEIN::CombatImpactType::GuardBreak;
		}
		else if (result.isBlocked)
		{
			impact.impactType = HEIN::CombatImpactType::Block;
		}
		else
		{
			impact.impactType = HEIN::CombatImpactType::Damage;
			impact.contactNormal = dir;
		}

		particleComp->OnCombatImpact(impact);
	}
	else if (attacker && !request.customImpactParticleCue.empty())
	{
		if (auto* ownerParticle = attacker->GetComponent<ParticleComponent>())
		{
			const DirectX::SimpleMath::Vector3 pos = request.hasImpactPoint
				? request.impactPoint
				: (victimTrans ? victimTrans->GetPosition() : DirectX::SimpleMath::Vector3::Zero);
			ownerParticle->EmitCue(request.customImpactParticleCue, pos, -dir, 1.0f);
		}
	}

	SoundComponent* impactSoundComp = victim->GetComponent<SoundComponent>();
	if (!impactSoundComp && attacker)
	{
		impactSoundComp = attacker->GetComponent<SoundComponent>();
	}
	if (impactSoundComp)
	{
		float audioIntensity = 1.0f;
		if (request.isHeavyAttack || request.isComboFinisher)
		{
			audioIntensity = 1.2f;
		}
		if (request.isGuardCounterAttack || result.isParried)
		{
			audioIntensity = 1.3f;
		}

		if (result.isParried)
		{
			PlayCombatImpactSound(*impactSoundComp, CombatImpactSoundType::ParryClash, audioIntensity);
		}
		else if (result.isGuardBroken || (bb && bb->isBlockBroken))
		{
			PlayCombatImpactSound(*impactSoundComp, CombatImpactSoundType::GuardBreak, audioIntensity);
		}
		else if (result.isBlocked)
		{
			PlayCombatImpactSound(*impactSoundComp, CombatImpactSoundType::BlockGuard, audioIntensity);
		}
		else if (applyDamage || request.applyDamageDirectly)
		{
			if (!request.customImpactSoundCue.empty())
			{
				impactSoundComp->PlayCueOrFallbackPath(request.customImpactSoundCue, AudioBus::CombatSFX, audioIntensity);
			}
			else
			{
				PlayCombatImpactSound(
					*impactSoundComp,
					(request.isHeavyAttack || request.isComboFinisher || request.isGuardCounterAttack)
						? CombatImpactSoundType::HeavyHit
						: CombatImpactSoundType::FleshHit,
					audioIntensity
				);
			}
		}
	}

	result.shouldCallerApplyDamage = (!request.applyDamageDirectly && applyDamage);
	return result;
}

bool CombatDamageResolver::ResolveMeleeInterceptor(
	Actor* attacker,
	Actor* victim,
	DamageDealerComponent* dealer,
	float& inOutDamage)
{
	if (!victim) return true;

	CombatStateMachineComponent* attackerSM = attacker ? attacker->GetComponent<CombatStateMachineComponent>() : nullptr;
	const StateConfig* attackerConfig = attackerSM ? attackerSM->GetCurrentStateConfig() : nullptr;
	const CombatStateType attackerStateType = attackerConfig ? attackerConfig->stateTypeEnum : CombatStateType::Normal;

	CombatHitRequest request;
	request.attacker = attacker;
	request.victim = victim;
	request.dealer = dealer;
	request.baseDamage = inOutDamage;
	const auto* attackerBB = attacker ? attacker->GetComponent<CombatBlackBoard>() : nullptr;
	const float surgeStaminaMult = (attackerBB && attackerBB->soulSurgeTimer > 0.0f)
		? std::max(1.0f, attackerBB->soulSurgeStaminaDamageMultiplier)
		: 1.0f;
	request.baseStaminaDamage = (attackerConfig ? attackerConfig->staminaDamage : GameConstants::Combat::DefaultStaminaDamage) * surgeStaminaMult;
	request.knockbackForce = dealer ? dealer->GetKnockbackForce() : GameConstants::Combat::DefaultKnockbackForce;
	request.respectBlockCooldown = true;
	request.allowGuard = true;
	request.allowDeflectAndParry = true;
	const bool forceStun = (attackerConfig && attackerConfig->forceStunOnHit);
	const auto* victimBB = victim->GetComponent<CombatBlackBoard>();
	const bool victimHasPoise = (victimBB != nullptr && victimBB->UsesMultiParryStagger());
	request.isHeavyAttack = (attackerConfig && attackerConfig->staminaDamage >= GameConstants::Combat::HeavyAttackStaminaThreshold);
	request.isComboFinisher = (attackerStateType == CombatStateType::ComboFinisher) ||
	                          (attackerConfig && attackerConfig->comboPermutationStep >= 3);
	request.isGuardCounterAttack = (attackerSM && attackerSM->IsGuardCounter()) || (attackerStateType == CombatStateType::GuardCounter);
	const bool breaksPoise = forceStun || request.isComboFinisher || request.isGuardCounterAttack;
	request.isUnblockable = forceStun;
	request.applyDamageDirectly = false;
	// Poised actors (e.g. bosses) resist stun from light attacks; only finishers, guard counters, or forceStunOnHit stun them.
	request.applyAntiComboBurst = !(forceStun || (victimHasPoise && breaksPoise));
	request.changeStunStateDirectly = forceStun || (victimHasPoise && breaksPoise);
	request.triggerStunOnUnblocked = victimHasPoise ? breaksPoise : true;
	request.blockedChipMultiplier = 0.0f;

	const CombatHitResult outcome = ResolveHit(request);
	if (outcome.ignored)
	{
		return false;
	}
	inOutDamage = outcome.finalDamage;
	return outcome.shouldCallerApplyDamage;
}
}
