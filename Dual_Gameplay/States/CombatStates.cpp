#include "pch.h"
#include "States/CombatStates.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/System/ColliderPrimitives.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Animation/MotionMatchingPoseSource.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Components/SocketComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Message/Messenger.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/EncounterTriggerComponent.h"
#include "Components/ProjectileEmitterComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Components/EquipmentLoadoutComponent.h"
#include <algorithm>
#include <cmath>

namespace HEIN
{
static int ResolveLocomotionAxis(Actor* owner, const CombatBlackBoard* bb)
{
    // Axis indices: Fwd, Bwd, Left, Right
    const auto* faction = owner ? owner->GetComponent<FactionComponent>() : nullptr;
    if (!owner || !bb || !faction || !faction->IsLockedOn() || faction->GetDirToTarget().LengthSquared() <= 0.001f)
    {
        return 0;
    }

    auto* tr = owner->GetComponent<TransformComponent>();
    if (!tr) return 0;

    DirectX::SimpleMath::Vector3 move = bb->moveIntent;
    move.y = 0.0f;
    if (move.LengthSquared() <= 0.001f) return 0;
    move.Normalize();

    DirectX::SimpleMath::Vector3 fwd = tr->GetForward();
    fwd.y = 0.0f;
    if (fwd.LengthSquared() > 0.0001f) fwd.Normalize();
    else fwd = DirectX::SimpleMath::Vector3::Forward;

    DirectX::SimpleMath::Vector3 right = tr->GetRight();
    right.y = 0.0f;
    if (right.LengthSquared() > 0.0001f) right.Normalize();
    else right = DirectX::SimpleMath::Vector3::Right;

    const float fwdDot = move.Dot(fwd);
    const float rightDot = move.Dot(right);
    if (std::abs(fwdDot) >= std::abs(rightDot))
    {
        return (fwdDot >= 0.0f) ? 0 : 1;
    }
    return (rightDot >= 0.0f) ? 3 : 2;
}

static bool IsLocomotionDrivenState(const StateConfig& cfg) noexcept
{
    if (cfg.useLocomotionBase) return true;
    return cfg.stateTypeEnum == CombatStateType::Normal &&
           cfg.isLooping &&
           !cfg.isAttack &&
           !cfg.isBlock &&
           !cfg.lockMovementDirection;
}

static void PushCombatLocomotionIntent(
    Actor* owner,
    const CombatBlackBoard* bb,
    AnimatorComponent* animator)
{
    if (!animator || !bb) return;

    static const uint8_t s_sprintBit = TagRegistry::Instance().GetOrRegisterBit("Sprint");
    static const uint8_t s_strafeBit = TagRegistry::Instance().GetOrRegisterBit("Strafe");

    const float timeScale = owner ? owner->GetEffectiveTimeScale() : 1.0f;
    const bool hasMoveIntent = (bb->moveIntent.LengthSquared() > 0.01f);
    const float intentSpeed = (bb->currentSpeed > 0.001f)
        ? (bb->currentSpeed * timeScale)
        : (hasMoveIntent ? timeScale : 0.0f);
    // Require Sprint clips only when the active state allows running speed so slow guarded states (e.g. Block) use Walk legs.
    float sprintMinSpeed = 30.0f;
    if (const auto* mm = animator->GetMotionMatchingPoseSource())
    {
        const MotionMatchingConfig& mmCfg = mm->GetConfig();
        sprintMinSpeed = 0.5f * (mmCfg.defaultWalkSpeed + mmCfg.defaultRunSpeed);
    }
    const bool stateAllowsSprint = (bb->currentStance != CombatStance::Blocking) && (intentSpeed >= sprintMinSpeed);
    const bool activeSprint = stateAllowsSprint && bb->isSprinting && hasMoveIntent && bb->CanSprint();

    LocomotionIntent intent;
    intent.desiredVelocity = bb->moveIntent * intentSpeed;
    intent.currentVelocity = bb->currentVelocity;
    intent.isGrounded = bb->isGrounded;

    const auto* faction = owner ? owner->GetComponent<FactionComponent>() : nullptr;
    const DirectX::SimpleMath::Vector3 dirToTarget = faction ? faction->GetDirToTarget() : DirectX::SimpleMath::Vector3::Zero;
    const bool hasLockTarget = (faction && faction->IsLockedOn()) && dirToTarget.LengthSquared() > 0.001f;
    // Match CharacterMovementComponent facing: strafe while walking locked-on, face move direction while sprinting.
    const bool lockStrafeActive = hasLockTarget && !activeSprint;
    intent.orientToMovement = !lockStrafeActive;
    if (lockStrafeActive)
    {
        intent.desiredFacing = dirToTarget;
    }
    else if (bb->moveIntent.LengthSquared() > 0.001f)
    {
        intent.desiredFacing = bb->moveIntent;
    }
    else if (auto* tr = owner ? owner->GetComponent<TransformComponent>() : nullptr)
    {
        intent.desiredFacing = tr->GetForward();
    }

    // Require Sprint clips only while moving with available stamina so stationary Shift stays Idle.
    if (s_sprintBit != TagBitset::INVALID_BIT)
    {
        if (activeSprint)
        {
            intent.requiredTags.SetBit(s_sprintBit);
        }
        else
        {
            intent.forbiddenTags.SetBit(s_sprintBit);
        }
    }
    if (lockStrafeActive && s_strafeBit != TagBitset::INVALID_BIT)
    {
        intent.requiredTags.SetBit(s_strafeBit);
    }
    animator->SetLocomotionIntent(intent);
}

static std::string SelectDynamicLocomotionClip(
    Actor* owner,
    const CombatBlackBoard* bb,
    const AnimatorComponent* animator,
    const std::string& fallbackClip)
{
    if (!animator) return fallbackClip;
    if (!bb || bb->moveIntent.LengthSquared() <= 0.01f)
    {
        return animator->HasAnimation("Idle") ? std::string("Idle") : fallbackClip;
    }

    static constexpr const char* kWalkClips[4] = { "Walk_Fwd", "Walk_Bwd", "Walk_Left", "Walk_Right" };
    static constexpr const char* kRunClips[4] = { "Run_Fwd", "Run_Bwd", "Run_Left", "Run_Right" };
    const int axis = ResolveLocomotionAxis(owner, bb);

    if (bb->currentStance != CombatStance::Blocking && bb->currentSpeed >= 30.0f && bb->isSprinting && bb->CanSprint())
    {
        if (animator->HasAnimation(kRunClips[axis])) return kRunClips[axis];
        if (animator->HasAnimation("Run_Fwd")) return "Run_Fwd";
    }
    if (animator->HasAnimation(kWalkClips[axis])) return kWalkClips[axis];
    if (animator->HasAnimation("Walk_Fwd")) return "Walk_Fwd";
    if (animator->HasAnimation("Walk")) return "Walk";
    return fallbackClip;
}

static bool TryDirectionalMoveTransition(
    Actor* owner,
    CombatStateMachineComponent* stateMachine,
    const StateConfig* config,
    const CombatBlackBoard* bb)
{
    if (!config || !stateMachine || !bb) return false;

    static constexpr const char* kSprintKeys[4] = { "OnSprintFwd", "OnSprintBwd", "OnSprintLeft", "OnSprintRight" };
    static constexpr const char* kMoveKeys[4] = { "OnMoveFwd", "OnMoveBwd", "OnMoveLeft", "OnMoveRight" };
    const int axis = ResolveLocomotionAxis(owner, bb);

    const char* candidates[6] = {};
    int count = 0;
    const bool activeSprint = bb->isSprinting && (bb->moveIntent.LengthSquared() > 0.01f) && bb->CanSprint();
    if (activeSprint)
    {
        candidates[count++] = kSprintKeys[axis];
        candidates[count++] = "OnSprint";
    }
    candidates[count++] = kMoveKeys[axis];
    if (axis == 2 || axis == 3)
    {
        candidates[count++] = "OnStrafe";
    }
    candidates[count++] = "OnMove";

    for (int i = 0; i < count; ++i)
    {
        auto it = config->transitions.find(candidates[i]);
        if (it == config->transitions.end()) continue;
        const TransitionData& t = it->second;
        if (t.requireHit || !stateMachine->HasState(t.targetState)) continue;
        if (t.targetState == config->stateName) return false;
        stateMachine->ChangeState(t.targetState, t.blendDuration);
        return true;
    }
    return false;
}

struct ResolvedEvadePlan
{
    DirectX::SimpleMath::Vector3 direction = DirectX::SimpleMath::Vector3::Forward;
    std::string clipName;
    bool isBackstep = false;
    bool usedFallbackClip = false;
    bool keepFacingTarget = false;
};

static ResolvedEvadePlan ResolveEvadePlan(
    Actor* owner,
    CombatBlackBoard* bb,
    const StateConfig& cfg,
    const AnimatorComponent* animator)
{
    ResolvedEvadePlan plan;
    auto* transform = owner ? owner->GetComponent<TransformComponent>() : nullptr;
    const auto* faction = owner ? owner->GetComponent<FactionComponent>() : nullptr;
    const bool isLockedOn = (faction != nullptr && faction->IsLockedOn());
    const DirectX::SimpleMath::Vector3 dirToTarget = faction ? faction->GetDirToTarget() : DirectX::SimpleMath::Vector3::Zero;

    DirectX::SimpleMath::Vector3 refFwd = (isLockedOn && dirToTarget.LengthSquared() > 0.001f)
        ? dirToTarget
        : (transform ? transform->GetForward() : DirectX::SimpleMath::Vector3(0.0f, 0.0f, -1.0f));
    refFwd.y = 0.0f;
    if (refFwd.LengthSquared() > 0.001f) refFwd.Normalize();
    else refFwd = DirectX::SimpleMath::Vector3(0.0f, 0.0f, -1.0f);

    DirectX::SimpleMath::Vector3 horizInput = bb ? bb->moveIntent : DirectX::SimpleMath::Vector3::Zero;
    horizInput.y = 0.0f;
    const bool hasMoveInput = (horizInput.LengthSquared() > 0.01f);
    if (hasMoveInput)
    {
        horizInput.Normalize();
    }

    const float fwdDot = hasMoveInput ? horizInput.Dot(refFwd) : -1.0f;
    const bool isLockedBackInput =
        (bb && isLockedOn && !bb->isSprinting &&
         cfg.lockOnBackBehavior == LockOnBackDodgeBehavior::BackstepHop &&
         fwdDot <= -0.55f);

    plan.isBackstep = (!hasMoveInput) || isLockedBackInput;

    auto PickFirstValidClip = [&](const std::vector<std::pair<std::string, bool>>& candidates) -> std::pair<std::string, bool>
    {
        if (animator)
        {
            for (const auto& c : candidates)
            {
                if (!c.first.empty() && animator->HasAnimation(c.first))
                {
                    return c;
                }
            }
        }
        return { cfg.animationName, true };
    };

    if (plan.isBackstep)
    {
        plan.direction = -refFwd;
        plan.keepFacingTarget = true;

        if (transform && isLockedOn && cfg.snapYawOnDodgeEnter)
        {
            DirectX::SimpleMath::Vector3 rot = transform->GetRotationEuler();
            rot.y = atan2f(refFwd.x, refFwd.z) + DirectX::XM_PI;
            rot.x = 0.0f;
            rot.z = 0.0f;
            transform->SetRotationEuler(rot);
        }

        const auto chosen = PickFirstValidClip({
            { cfg.backstepAnimationName, false },
            { "Backstep", false },
            { "Dodge_Bwd", false },
            { "Jump_Bwd", false },
            { cfg.backstepUseHop ? std::string("Jump") : std::string(""), true },
            { "Walk_Bwd", true },
            { cfg.animationName, true }
        });
        plan.clipName = chosen.first;
        plan.usedFallbackClip = chosen.second;
    }
    else
    {
        plan.direction = horizInput;
        plan.keepFacingTarget = !cfg.rotateToDodgeDirection;
        plan.clipName = cfg.animationName;

        if (!cfg.rotateToDodgeDirection && animator && bb && isLockedOn)
        {
            bb->moveIntent = plan.direction;
            const int axis = ResolveLocomotionAxis(owner, bb);
            const std::string axisClips[4] = {
                cfg.dodgeFwdAnimationName.empty() ? "Dodge_Fwd" : cfg.dodgeFwdAnimationName,
                cfg.dodgeBwdAnimationName.empty() ? "Dodge_Bwd" : cfg.dodgeBwdAnimationName,
                cfg.dodgeLeftAnimationName.empty() ? "Dodge_Left" : cfg.dodgeLeftAnimationName,
                cfg.dodgeRightAnimationName.empty() ? "Dodge_Right" : cfg.dodgeRightAnimationName
            };
            if (!axisClips[axis].empty() && animator->HasAnimation(axisClips[axis]))
            {
                plan.clipName = axisClips[axis];
            }
            else
            {
                // No directional dash clip available for this axis; turn into roll direction instead
                plan.keepFacingTarget = false;
            }
        }

        if (!plan.keepFacingTarget && transform && cfg.snapYawOnDodgeEnter)
        {
            DirectX::SimpleMath::Vector3 rot = transform->GetRotationEuler();
            rot.y = atan2f(plan.direction.x, plan.direction.z) + DirectX::XM_PI;
            rot.x = 0.0f;
            rot.z = 0.0f;
            transform->SetRotationEuler(rot);
        }
    }

    return plan;
}

// ==============================================================================
// UNIVERSAL DATA-DRIVEN COMBAT STATE
// ==============================================================================
HEIN::UniversalCombatState::UniversalCombatState(const StateConfig* config)
    : m_config(config)
{
}

void HEIN::UniversalCombatState::OnEnter(Actor* owner, CombatStateMachineComponent* /*stateMachine*/, float blendDuration)
{
    if (!m_config) return;

    m_timer = 0.0f;
    m_windupHoldTimer = 0.0f;
    m_hasTriggeredWindupPause = false;
    m_isInWindupPause = false;
    m_isWeaponHitboxActive = false;
    m_hasSpawnedShockwave = false;
    m_hasQueuedTransition = false;
    m_stopDebounceTimer = 0.0f;

    if (owner)
    {
        owner->ForEachComponent<ICollisionShapeProvider>([](ICollisionShapeProvider* provider)
        {
            if (provider) provider->ClearRuntimeModifiers();
        });
    }

    if (owner)
    {
        float playbackSpeed = (m_config->strikeSpeedMultiplier > 0.05f) ? m_config->strikeSpeedMultiplier : 1.0f;
        owner->SetLocalTimeScale(playbackSpeed);
        if (m_config->isAttack)
        {
            // One Attack = One Time Damage: clear the weapon's hit registry at the start of every new swing
            Messenger::Dispatch(owner->GetID(), Message::HITBOX_RESET);
        }
    }

    m_isBackstep = false;
    std::string evadeClipOverride;
    bool evadeFallbackClip = false;
    auto* animator = owner ? owner->GetComponent<AnimatorComponent>() : nullptr;

    auto* blackboard = owner->GetComponent<CombatBlackBoard>();
    if (blackboard)
    {
        blackboard->keepFacingTargetOnDodge = false;
        blackboard->isMovementDirectionLocked = false;
        // Reset active parry timer and anti-combo consecutive hits counter
        if (blackboard->CanGuard())
        {
            blackboard->blockActiveTimer = 0.0f;
            if (m_config->isAttack && !m_config->isGuardCounter && !m_config->isBlock)
            {
                blackboard->deflectStacks = 0;
            }
        }
        if (m_config->isAttack || m_config->stateName == "Idle" || m_config->moveSpeed <= 0.001f)
        {
            blackboard->consecutiveHitsTaken = 0;
        }

        m_triggeredEffects.assign(m_config->effects.size(), false);
        m_effectRepeatTimers.assign(m_config->effects.size(), 0.0f);
        bool isBlockState = m_config->IsBlockState();
        bool isDodgeState = m_config->IsDodgeState();
        bool isJumpState = m_config->IsJumpState();
        bool isFallState = m_config->IsFallState();
        bool isLandState = m_config->IsLandState();
        bool isStunState = m_config->IsStunState();

        // Spend an air-jump charge if launching while already airborne, and clear charges on touchdown.
        if (isJumpState && !blackboard->isGrounded)
        {
            blackboard->airJumpsUsed++;
        }
        else if (isLandState)
        {
            blackboard->airJumpsUsed = 0;
            blackboard->ungroundedTimer = 0.0f;
        }

        blackboard->isAttacking = m_config->isAttack;
        blackboard->isJumping = isJumpState;

        if (isBlockState)
        {
            blackboard->currentStance = CombatStance::Blocking;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else if (isStunState)
        {
            blackboard->currentStance = CombatStance::Staggered;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else if (m_config->isAttack)
        {
            blackboard->currentStance = (m_config->windupPauseDuration > 0.0f)
                ? CombatStance::AttackWindup
                : CombatStance::AttackRelese;
            blackboard->lastAttackHit = false;

            // Sync 3-hit permutation index (123, 132, 213, 231, 312, 321)
            if (blackboard->UsesMultiParryStagger() && (m_config->comboPermutationStep >= 0 || m_config->stateName.find("Combo") == 0))
            {
                if (blackboard->activeComboSequence.empty())
                {
                    blackboard->RollNextBossComboPattern();
                }
                if (m_config->comboPermutationStep >= 0)
                {
                    blackboard->comboIndex = m_config->comboPermutationStep;
                }
                else
                {
                    for (size_t i = 0; i < blackboard->activeComboSequence.size(); ++i)
                    {
                        if (blackboard->activeComboSequence[i] == m_config->stateName)
                        {
                            blackboard->comboIndex = static_cast<int>(i);
                            break;
                        }
                    }
                }
            }
        }
        else if (isJumpState || isFallState)
        {
            blackboard->currentStance = CombatStance::Jumping;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else if (isDodgeState)
        {
            blackboard->currentStance = CombatStance::Dodging;
            blackboard->dodgeCooldownTimer = blackboard->maxDodgeCooldown;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else if (m_config->stateName == "Strafe")
        {
            blackboard->currentStance = CombatStance::Strafing;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else if (m_config->moveSpeed > 0.0f)
        {
            blackboard->currentStance = CombatStance::Walking;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }
        else
        {
            blackboard->currentStance = CombatStance::Idle;
            if (blackboard->UsesMultiParryStagger()) blackboard->comboIndex = 0;
        }

        if (blackboard->useStamina && m_config->staminaCost > 0.0f)
        {
            blackboard->ConsumeStamina(m_config->staminaCost, m_config->staminaRegenDelay);
        }

        if (blackboard->useMana && m_config->manaCost > 0.0f)
        {
            blackboard->ConsumeMana(m_config->manaCost, m_config->staminaRegenDelay);
        }

        if (!m_config->stateName.empty())
        {
            if (auto* loadout = owner->GetComponent<EquipmentLoadoutComponent>())
            {
                loadout->TriggerCooldownByState(m_config->stateName);
            }
        }

        if (m_config->IsDeathState())
        {
            blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            blackboard->currentSpeed = 0.0f;
            blackboard->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
            // Freeze AI, release lock-on targeting, and stop sliding while the death animation plays out.
            if (owner)
            {
                if (auto* bt = owner->GetComponent<BehaviourTreeComponent>())
                {
                    bt->SetPaused(true);
                }
                if (auto* faction = owner->GetComponent<FactionComponent>())
                {
                    faction->SetLockedOn(false);
                    faction->AddTargetLock(owner);
                }
                if (auto* cm = owner->GetComponent<CharacterMovementComponent>())
                {
                    cm->ClearImpulse();
                }
                if (auto* rb = owner->GetComponent<RigidBodyComponent>())
                {
                    rb->SetHorizontalVelocity(DirectX::SimpleMath::Vector3::Zero);
                }
            }
        }
        else if (isDodgeState)
        {
            ResolvedEvadePlan plan = ResolveEvadePlan(owner, blackboard, *m_config, animator);
            m_isBackstep = plan.isBackstep;
            m_lockedDirection = plan.direction;
            blackboard->keepFacingTargetOnDodge = plan.keepFacingTarget;
            blackboard->moveIntent = m_lockedDirection;
            evadeClipOverride = plan.clipName;
            evadeFallbackClip = plan.usedFallbackClip;
        }
        else if (m_config->lockMovementDirection && !isStunState && m_config->moveSpeed > 0.01f)
        {
            // Committed straight-line charge (e.g. bull rush / dash attack): pick direction once on enter and hold it.
            DirectX::SimpleMath::Vector3 chargeDir = DirectX::SimpleMath::Vector3::Zero;
            if (auto* faction = owner ? owner->GetComponent<FactionComponent>() : nullptr)
            {
                faction->RefreshTargetDirectionAndDistance();
                chargeDir = faction->GetDirToTarget();
                chargeDir.y = 0.0f;
            }
            if (chargeDir.LengthSquared() <= 0.001f && blackboard->moveIntent.LengthSquared() > 0.001f)
            {
                chargeDir = blackboard->moveIntent;
                chargeDir.y = 0.0f;
            }
            auto* transform = owner ? owner->GetComponent<TransformComponent>() : nullptr;
            if (chargeDir.LengthSquared() <= 0.001f && transform)
            {
                chargeDir = transform->GetForward();
                chargeDir.y = 0.0f;
            }
            if (chargeDir.LengthSquared() > 0.001f)
            {
                chargeDir.Normalize();
            }
            else
            {
                chargeDir = DirectX::SimpleMath::Vector3::Forward;
            }

            m_lockedDirection = chargeDir;
            blackboard->isMovementDirectionLocked = true;
            blackboard->moveIntent = m_lockedDirection;
            if (transform)
            {
                DirectX::SimpleMath::Vector3 rot = transform->GetRotationEuler();
                rot.y = atan2f(m_lockedDirection.x, m_lockedDirection.z) + DirectX::XM_PI;
                rot.x = 0.0f;
                rot.z = 0.0f;
                transform->SetRotationEuler(rot);
            }
        }

        blackboard->currentSpeed = m_isBackstep
            ? (m_config->moveSpeed * std::max(0.1f, m_config->backstepSpeedMultiplier))
            : m_config->moveSpeed;
        blackboard->currentTurnSpeed = m_config->turnSpeed;

        DirectX::SimpleMath::Vector3 launchVelocity = m_config->enterImpulse;
        const float effectiveJumpHeight = (m_isBackstep && m_config->backstepUseHop)
            ? std::max(m_config->jumpHeight, m_config->backstepHopHeight)
            : m_config->jumpHeight;
        if (effectiveJumpHeight > 0.001f)
        {
            auto* rb = owner->GetComponent<RigidBodyComponent>();
            const float gravityScale = rb ? rb->GetGravityScale() : 1.0f;
            const float effectiveGravity = std::max(0.001f, std::abs(RigidBodyComponent::GRAVITY_FORCE) * gravityScale);
            launchVelocity.y = std::sqrt(2.0f * effectiveGravity * effectiveJumpHeight);
        }

        if (launchVelocity.LengthSquared() > 0.0001f)
        {
            if (auto* movement = owner->GetComponent<CharacterMovementComponent>())
            {
                movement->ApplyLaunchVelocity(launchVelocity);
            }
        }
    }

    const std::string resolvedAnim = !evadeClipOverride.empty() ? evadeClipOverride : m_config->animationName;
    if (m_isBackstep && evadeFallbackClip)
    {
        m_actualDuration = (m_config->backstepDuration > 0.05f) ? m_config->backstepDuration : 0.48f;
    }
    else
    {
        m_actualDuration = m_config->stateDuration;
        if (animator != nullptr && !resolvedAnim.empty())
        {
            float animDur = animator->GetAnimationDuration(resolvedAnim);
            if (m_actualDuration <= 0.0f)
            {
                m_actualDuration = (animDur > 0.01f) ? animDur : 1.0f;
            }
            else if (m_isBackstep && !evadeClipOverride.empty() && animDur > 0.01f)
            {
                // Real backstep clips (e.g. Backflip) dictate full playback duration so airborne motion never truncates early.
                m_actualDuration = animDur;
            }
            else if (!evadeClipOverride.empty() && animDur > 0.01f)
            {
                m_actualDuration = std::min(m_actualDuration, animDur);
            }
        }
    }
    if (m_actualDuration <= 0.0f) m_actualDuration = 1.0f;

    if (animator != nullptr)
    {
        const bool locomotionDriven = IsLocomotionDrivenState(*m_config);
        animator->SetLocomotionDriven(locomotionDriven);
        // Only layer ground upper-body weapon stance onto an action when explicitly requested by data.
        animator->SetKeepStanceInAction(m_config->keepStanceInAction);

        if (locomotionDriven && blackboard)
        {
            PushCombatLocomotionIntent(owner, blackboard, animator);
            animator->DriveLocomotionImmediate(0.0f);
        }
        else
        {
            std::string primaryClip = resolvedAnim;
            if (m_config->useLocomotionBase && blackboard)
            {
                primaryClip = SelectDynamicLocomotionClip(owner, blackboard, animator, resolvedAnim);
            }
            else if (blackboard &&
                     m_config->useDirectionalVariants &&
                     blackboard->moveIntent.LengthSquared() > 0.01f &&
                     !resolvedAnim.empty())
            {
                static constexpr const char* kAxisSuffix[4] = { "_Fwd", "_Bwd", "_Left", "_Right" };
                const int axis = ResolveLocomotionAxis(owner, blackboard);
                const std::string dirClip = resolvedAnim + kAxisSuffix[axis];
                if (animator->HasAnimation(dirClip))
                {
                    primaryClip = dirClip;
                }
            }
            const bool loopPrimary = m_config->isLooping;
            const bool restartPrimary = m_config->useLocomotionBase ? false : !loopPrimary;

            if (!primaryClip.empty())
            {
                if (m_config->animStartTime > 0.001f)
                {
                    const ClipHandle clipHandle = animator->GetClipHandle(primaryClip);
                    if (clipHandle.IsValid())
                    {
                        PoseSourceCommand cmd;
                        cmd.clip = clipHandle;
                        cmd.blendDuration = blendDuration;
                        cmd.seekTime = m_config->animStartTime;
                        cmd.looping = loopPrimary;
                        cmd.forceRestart = restartPrimary;
                        cmd.hasCommand = true;
                        animator->ApplyPoseSourceCommand(cmd);
                    }
                    else
                    {
                        animator->CrossfadeAnimation(primaryClip, blendDuration, restartPrimary);
                    }
                }
                else
                {
                    animator->CrossfadeAnimation(primaryClip, blendDuration, restartPrimary);
                }
            }
        }

        if (!m_config->secondaryAnimationName.empty())
        {
            const bool loopOverlay = m_config->overlayLoops || m_config->isLooping;
            HumanoidBone splitBone = HumanoidBone::Spine;
            SkeletonProfile::TryParseBoneName(m_config->overlaySplitBone, splitBone);
            animator->SetOverlayAnimation(
                m_config->secondaryAnimationName,
                blendDuration,
                loopOverlay,
                splitBone,
                !loopOverlay
            );
        }
        else
        {
            animator->ClearOverlayAnimation(blendDuration);
        }
    }
}

void HEIN::UniversalCombatState::Update(Actor* owner, CombatStateMachineComponent* stateMachine, float deltaTime)
{
    if (!m_config) return;

    // During Hitstop (Hit Freeze), hold the state timeline and wind-up pause timer completely still
    if (owner && owner->IsHitstopped())
    {
        return;
    }

    m_timer += deltaTime;

    auto* blackboard = owner->GetComponent<CombatBlackBoard>();
    bool isDodge = (m_config->lockMovementDirection || m_config->invincibilityEnd > 0.0f || m_config->stateName == "Dodge" || m_config->stateType == "Dodge");
    bool isBlock = m_config->IsBlockState();

    // Souls-like Anticipation Frame Interpolation Pause & Active Hitbox Window
    if (m_config->isAttack && owner != nullptr)
    {
        if (m_config->windupPauseDuration > 0.0f)
        {
            if (!m_hasTriggeredWindupPause && m_timer >= m_config->windupPauseStart)
            {
                m_hasTriggeredWindupPause = true;
                m_isInWindupPause = true;
                m_windupHoldTimer = 0.0f;
                owner->SetLocalTimeScale(m_config->windupTimeScale);
                if (blackboard)
                {
                    blackboard->currentStance = CombatStance::AttackWindup;
                }
            }

            if (m_isInWindupPause)
            {
                float rawDt = (owner->GetUnscaledDeltaTime() > 0.0f) ? owner->GetUnscaledDeltaTime() : 0.016f;
                m_windupHoldTimer += rawDt;
                owner->SetLocalTimeScale(m_config->windupTimeScale);

                if (m_windupHoldTimer >= m_config->windupPauseDuration)
                {
                    m_isInWindupPause = false;
                    float releaseScale = (m_config->strikeSpeedMultiplier > 0.05f) ? m_config->strikeSpeedMultiplier : 1.0f;
                    owner->SetLocalTimeScale(releaseScale);
                    if (blackboard)
                    {
                        blackboard->currentStance = CombatStance::AttackRelese;
                    }
                }
            }
            else if (m_hasTriggeredWindupPause && m_timer >= m_actualDuration * 0.78f)
            {
                owner->SetLocalTimeScale(1.0f);
                if (blackboard)
                {
                    blackboard->currentStance = CombatStance::AttackRecovery;
                }
            }
        }

        // Active Weapon Hitbox Window: off during wind-up & anticipation pause, active during strike release
        float activeStart = (m_config->hitboxStart > 0.0f)
            ? m_config->hitboxStart
            : ((m_config->windupPauseDuration > 0.0f) ? m_config->windupPauseStart : 0.0f);
        float activeEnd = (m_config->hitboxEnd > 0.0f)
            ? m_config->hitboxEnd
            : (m_actualDuration * 0.85f);

        m_isWeaponHitboxActive = (!m_isInWindupPause) &&
                                 (m_config->windupPauseDuration <= 0.0f || m_hasTriggeredWindupPause) &&
                                 (m_timer >= activeStart && m_timer <= activeEnd);

        // Backward compatibility fallback for single shockwave property if effects array is empty
        if (m_config->effects.empty() && m_config->emitShockwave && m_timer >= activeStart && !m_hasSpawnedShockwave)
        {
            m_hasSpawnedShockwave = true;
            if (auto* emitter = owner->GetComponent<ShockwaveEmitterComponent>())
            {
                emitter->EmitShockwaveFromOffset(
                    DirectX::SimpleMath::Vector3(0.0f, 0.0f, m_config->shockwaveForwardOffset),
                    m_config->shockwaveRadius,
                    m_config->shockwaveDuration,
                    m_config->shockwaveDamage,
                    m_config->shockwaveKnockback,
                    m_config->shockwaveIsGroundOnly
                );
            }
        }
    }
    else
    {
        m_isWeaponHitboxActive = false;
    }

    // Execute modular state action effects (Shockwaves, Camera Shakes, VFX, Sounds) across ALL combat states
    if (owner != nullptr)
    {
        if (m_triggeredEffects.size() != m_config->effects.size())
        {
            m_triggeredEffects.resize(m_config->effects.size(), false);
        }
        if (m_effectRepeatTimers.size() != m_config->effects.size())
        {
            m_effectRepeatTimers.resize(m_config->effects.size(), 0.0f);
        }
        for (size_t idx = 0; idx < m_config->effects.size(); ++idx)
        {
            const auto& effect = m_config->effects[idx];
            bool shouldTrigger = (m_timer >= effect.triggerTime && !m_triggeredEffects[idx]);
            if (!shouldTrigger && m_triggeredEffects[idx] && effect.type == StateEffectType::VFX && effect.vfxRepeatInterval > 0.05f)
            {
                m_effectRepeatTimers[idx] += deltaTime;
                if (m_effectRepeatTimers[idx] >= effect.vfxRepeatInterval)
                {
                    m_effectRepeatTimers[idx] = std::fmod(m_effectRepeatTimers[idx], effect.vfxRepeatInterval);
                    shouldTrigger = true;
                }
            }
            if (shouldTrigger)
            {
                m_triggeredEffects[idx] = true;
                if (effect.type == StateEffectType::VFX)
                {
                    ParticleComponent* pc = owner->GetComponent<ParticleComponent>();
                    if (!pc && owner->GetActorManager())
                    {
                        for (ActorID childID : owner->GetChildren())
                        {
                            if (Actor* child = owner->GetActorManager()->GetActor(childID))
                            {
                                pc = child->GetComponent<ParticleComponent>();
                                if (pc) break;
                            }
                        }
                    }
                    if (pc)
                    {
                        const DirectX::SimpleMath::Vector4* tintPtr = effect.vfxOverrideColor ? &effect.vfxColorTint : nullptr;
                        const float intensity = (effect.vfxIntensity > 0.05f) ? effect.vfxIntensity : 1.0f;
                        if (!effect.vfxAssetPath.empty())
                        {
                            const std::string cueName = effect.assetKey;
                            if (effect.vfxFollowOwner)
                            {
                                pc->EmitAssetCueFollowingActor(effect.vfxAssetPath, cueName, effect.vfxLocalOffset, effect.vfxUseOwnerForward, intensity, effect.vfxLocalRotationDeg, tintPtr);
                            }
                            else
                            {
                                DirectX::SimpleMath::Vector3 emitPos = DirectX::SimpleMath::Vector3::Zero;
                                DirectX::SimpleMath::Vector3 emitDir = DirectX::SimpleMath::Vector3::UnitY;
                                HEIN::ParticleComponent::ResolveActorEmitTransform(owner, effect.vfxLocalOffset, effect.vfxUseOwnerForward, emitPos, emitDir);
                                pc->EmitAssetCue(effect.vfxAssetPath, cueName, emitPos, emitDir, intensity, effect.vfxLocalRotationDeg, tintPtr);
                            }
                        }
                        else
                        {
                            const std::string cueName = !effect.assetKey.empty() ? effect.assetKey : std::string("OnDamage");
                            if (effect.vfxFollowOwner)
                            {
                                pc->EmitCueFollowingActor(cueName, effect.vfxLocalOffset, effect.vfxUseOwnerForward, intensity, effect.vfxLocalRotationDeg, tintPtr);
                            }
                            else
                            {
                                DirectX::SimpleMath::Vector3 emitPos = DirectX::SimpleMath::Vector3::Zero;
                                DirectX::SimpleMath::Vector3 emitDir = DirectX::SimpleMath::Vector3::UnitY;
                                HEIN::ParticleComponent::ResolveActorEmitTransform(owner, effect.vfxLocalOffset, effect.vfxUseOwnerForward, emitPos, emitDir);
                                pc->EmitCue(cueName, emitPos, emitDir, intensity, effect.vfxLocalRotationDeg, tintPtr);
                            }
                        }
                    }
                }
                else if (effect.type == StateEffectType::Shockwave)
                {
                    if (auto* emitter = owner->GetComponent<ShockwaveEmitterComponent>())
                    {
                        emitter->EmitShockwaveFromOffset(
                            DirectX::SimpleMath::Vector3(0.0f, 0.0f, effect.forwardOffset),
                            effect.radius,
                            effect.duration,
                            effect.damage,
                            effect.knockbackForce,
                            effect.isGroundOnly
                        );
                    }
                }
                else if (effect.type == StateEffectType::Projectile)
                {
                    auto* emitter = owner->GetComponent<ProjectileEmitterComponent>();
                    if (!emitter)
                    {
                        emitter = owner->AddComponent<ProjectileEmitterComponent>(owner->GetActorManager());
                    }

                    DirectX::SimpleMath::Vector3 ownerPos = DirectX::SimpleMath::Vector3::Zero;
                    DirectX::SimpleMath::Vector3 forward = DirectX::SimpleMath::Vector3::UnitZ;
                    DirectX::SimpleMath::Matrix worldMat = DirectX::SimpleMath::Matrix::Identity;
                    if (auto* tr = owner->GetComponent<TransformComponent>())
                    {
                        ownerPos = tr->GetPosition();
                        forward = tr->GetForward();
                        worldMat = tr->GetWorldMatrix();
                    }
                    forward.y = 0.0f;
                    if (forward.LengthSquared() > 1e-4f) forward.Normalize();
                    else forward = DirectX::SimpleMath::Vector3::UnitZ;

                    DirectX::SimpleMath::Vector3 spawnOrigin = ownerPos + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f) + forward * 4.0f;
                    const std::string& socketName = !effect.projectileSocket.empty()
                        ? effect.projectileSocket
                        : (blackboard ? blackboard->projectileSocket : std::string());
                    if (!socketName.empty())
                    {
                        std::wstring wSocket = HEIN::StringUtils::ToWString(socketName);
                        bool resolvedSocket = false;
                        if (auto* sockComp = owner->GetComponent<SocketComponent>())
                        {
                            if (sockComp->HasSocket(wSocket))
                            {
                                spawnOrigin = sockComp->GetSocketWorldMatrix(wSocket).Translation();
                                resolvedSocket = true;
                            }
                        }
                        if (!resolvedSocket)
                        {
                            if (auto* skelModel = owner->GetComponent<SkinnedModelComponent>())
                            {
                                if (skelModel->GetBoneIndex(wSocket) >= 0)
                                {
                                    spawnOrigin = skelModel->GetBoneWorldPosition(wSocket.c_str(), worldMat);
                                }
                            }
                        }
                    }

                    float maxAimDist = (blackboard && blackboard->maxAttackRange > 1.0f)
                        ? blackboard->maxAttackRange
                        : 120.0f;
                    const float projReach = (effect.projectileSpeed > 1.0f && effect.projectileLifetime > 0.05f)
                        ? (effect.projectileSpeed * effect.projectileLifetime)
                        : maxAimDist;
                    maxAimDist = std::min(maxAimDist, projReach);
                    const float maxAimDistSq = maxAimDist * maxAimDist;

                    auto isValidProjectileTarget = [&](Actor* cand, float& outDistSq) -> bool
                    {
                        if (!cand || !cand->IsActive() || cand == owner) return false;
                        const auto* candFaction = cand->GetComponent<FactionComponent>();
                        if (candFaction && !candFaction->IsTargetable()) return false;
                        if (const auto* ownerFaction = owner->GetComponent<FactionComponent>())
                        {
                            if (!ownerFaction->IsHostileTo(candFaction)) return false;
                        }
                        auto* candHealth = cand->GetComponent<HealthComponent>();
                        if (!candHealth || candHealth->isDead() || candHealth->IsInvincible()) return false;
                        if (const auto* enc = cand->GetComponent<EncounterTriggerComponent>())
                        {
                            if (enc->IsEncounterDormant()) return false;
                        }
                        auto* candTr = cand->GetComponent<TransformComponent>();
                        if (!candTr) return false;
                        outDistSq = (candTr->GetPosition() - ownerPos).LengthSquared();
                        return outDistSq <= maxAimDistSq;
                    };

                    Actor* targetActor = nullptr;
                    if (ActorManager* mgr = owner->GetActorManager())
                    {
                        ActorID tid = INVALID_ACTOR_ID;
                        if (auto* tracking = owner->GetComponent<FactionComponent>())
                        {
                            if (tracking->IsLockedOn()) tid = tracking->GetTargetID();
                        }
                        if (tid != INVALID_ACTOR_ID)
                        {
                            targetActor = mgr->GetActor(tid);
                            float lockedDistSq = 0.0f;
                            if (!isValidProjectileTarget(targetActor, lockedDistSq))
                            {
                                targetActor = nullptr;
                            }
                        }
                        if (!targetActor)
                        {
                            float bestDistSq = maxAimDistSq;
                            for (auto* candBB : mgr->GetActiveComponents<CombatBlackBoard>())
                            {
                                if (!candBB) continue;
                                Actor* cand = candBB->GetOwner();
                                float dSq = 0.0f;
                                if (!isValidProjectileTarget(cand, dSq)) continue;
                                auto* candTr = cand->GetComponent<TransformComponent>();
                                if (!candTr) continue;

                                if (dSq < bestDistSq)
                                {
                                    DirectX::SimpleMath::Vector3 flatTo = candTr->GetPosition() - ownerPos;
                                    flatTo.y = 0.0f;
                                    if (flatTo.LengthSquared() > 1e-4f)
                                    {
                                        flatTo.Normalize();
                                        if (flatTo.Dot(forward) > 0.25f)
                                        {
                                            bestDistSq = dSq;
                                            targetActor = cand;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    DirectX::SimpleMath::Vector3 aimDir = forward;
                    if (targetActor)
                    {
                        if (auto* targetTr = targetActor->GetComponent<TransformComponent>())
                        {
                            DirectX::SimpleMath::Vector3 targetCenter = targetTr->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 9.0f, 0.0f);
                            DirectX::SimpleMath::Vector3 toTarget = targetCenter - spawnOrigin;
                            if (toTarget.LengthSquared() > 1e-4f)
                            {
                                toTarget.Normalize();
                                aimDir = toTarget;
                            }
                        }
                    }

                    ProjectileParams params;
                    params.origin = spawnOrigin;
                    params.direction = aimDir;
                    params.speed = effect.projectileSpeed;
                    params.gravityScale = effect.projectileGravityScale;
                    params.homingTurnRate = effect.projectileHomingTurnRate;
                    params.radius = effect.projectileRadius;
                    params.damage = effect.projectileDamage;
                    params.knockbackForce = effect.projectileKnockback;
                    params.maxLifetime = effect.projectileLifetime;
                    params.explosionRadius = effect.projectileExplosionRadius;
                    params.color = DirectX::SimpleMath::Color(
                        effect.projectileColor.x,
                        effect.projectileColor.y,
                        effect.projectileColor.z,
                        effect.projectileColor.w
                    );
                    if (!effect.assetKey.empty())
                    {
                        params.impactSoundCue = effect.assetKey;
                    }
                    params.modelPath = effect.projectileModelPath;
                    params.modelScale = effect.projectileModelScale;
                    params.spinAxisSpeedDeg = effect.projectileSpinAxisSpeedDeg;
                    params.headParticleCue = effect.projectileHeadVFXCue;
                    params.flightParticleCue = effect.projectileFlightVFXCue;
                    params.flightParticleInterval = effect.projectileFlightVFXInterval;
                    params.impactParticleCue = !effect.projectileImpactVFXCue.empty() ? effect.projectileImpactVFXCue : std::string("OnDamage");
                    params.portalParticleCue = effect.projectilePortalVFXCue;
                    params.vfxAssetPath = effect.projectileVFXAssetPath;
                    params.overrideVFXColor = effect.projectileOverrideVFXColor;
                    params.explodeOnGroundContact = effect.projectileExplodeOnGround || effect.projectileSkyBarrage;
                    params.groundY = ownerPos.y;
                    if (targetActor)
                    {
                        if (auto* targetTr = targetActor->GetComponent<TransformComponent>())
                        {
                            params.groundY = targetTr->GetPosition().y;
                        }
                    }
                    params.targetActor = targetActor;

                    if (effect.projectileSkyBarrage)
                    {
                        emitter->EmitSkyBarrage(
                            params,
                            std::max(1, effect.projectileCount),
                            effect.projectileBarrageDelayStep,
                            effect.projectileBarrageHeight,
                            effect.projectileBarrageScatterRadius,
                            effect.projectileBarrageForwardDist,
                            effect.projectileBarrageAngleDeg
                        );
                    }
                    else
                    {
                        emitter->EmitProjectileBurst(params, std::max(1, effect.projectileCount), effect.projectileSpreadAngle);
                    }
                }
                else if (effect.type == StateEffectType::ResetWeaponSwing)
                {
                    Messenger::Dispatch(owner->GetID(), Message::HITBOX_RESET);
                }
                else if (effect.type == StateEffectType::SoundCue)
                {
                    if (auto* soundComp = owner->GetComponent<SoundComponent>())
                    {
                        soundComp->PlayCueOrFallbackPath(effect.assetKey, AudioBus::CombatSFX, 1.0f);
                    }
                    else if (!effect.assetKey.empty())
                    {
                        SidechainDuckConfig noDuck;
                        DirectX::SimpleMath::Vector3 pos = DirectX::SimpleMath::Vector3::Zero;
                        if (auto* tr = owner->GetComponent<TransformComponent>())
                        {
                            pos = tr->GetPosition();
                        }
                        if (auto* audio = AudioSystem::GetInstance())
                        {
                            if (!audio->PlayCue(
                                effect.assetKey,
                                AudioBus::CombatSFX,
                                1.0f,
                                0.0f,
                                false,
                                false,
                                pos,
                                15.0f,
                                160.0f,
                                noDuck,
                                owner->GetID(),
                                effect.assetKey
                            ))
                            {
                                audio->PlayCue(
                                    effect.assetKey + ".wav",
                                    AudioBus::CombatSFX,
                                    1.0f,
                                    0.0f,
                                    false,
                                    false,
                                    pos,
                                    15.0f,
                                    160.0f,
                                    noDuck,
                                    owner->GetID(),
                                    effect.assetKey
                                );
                            }
                        }
                    }
                }
            }
        }
    }

    if (blackboard)
    {
        const bool inBackstepPlantPhase = m_isBackstep && (m_actualDuration > 0.01f) && (m_timer >= m_actualDuration * 0.72f);
        // Brake committed straight-line charges (e.g. Boss stampede) cleanly once the active hitbox window finishes.
        const bool inChargePlantPhase = m_config->isAttack && m_config->lockMovementDirection && (m_config->hitboxEnd > 0.0f) && (m_timer >= m_config->hitboxEnd);
        if (inBackstepPlantPhase || inChargePlantPhase)
        {
            blackboard->currentSpeed = 0.0f;
            blackboard->currentTurnSpeed = m_config->turnSpeed;
            blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            const float damp = std::exp(-18.0f * deltaTime);
            blackboard->currentVelocity.x *= damp;
            blackboard->currentVelocity.z *= damp;
        }
        else
        {
            blackboard->currentSpeed = m_config->moveSpeed;
            blackboard->currentTurnSpeed = m_config->turnSpeed;

            if (m_config->lockMovementDirection || isDodge)
            {
                blackboard->moveIntent = m_lockedDirection;
            }
        }
    }

    if (IsLocomotionDrivenState(*m_config) && blackboard && owner)
    {
        if (auto* animator = owner->GetComponent<AnimatorComponent>())
        {
            // Keep cinematic or scripted clip locks intact until locomotion driving is re-enabled.
            if (animator->IsLocomotionDriven())
            {
                PushCombatLocomotionIntent(owner, blackboard, animator);
            }
        }
    }

    auto* health = owner->GetComponent<HealthComponent>();
    if (health)
    {
        bool isInvincible = (m_config->invincibilityEnd > 0.0f &&
                             m_timer >= m_config->invincibilityStart &&
                             m_timer <= m_config->invincibilityEnd);
        health->SetGameplayInvincible(isInvincible);
    }

    if (!m_config->colliderModifiers.empty() && owner != nullptr)
    {
        owner->ForEachComponent<ICollisionShapeProvider>([](ICollisionShapeProvider* provider)
        {
            if (provider) provider->ClearRuntimeModifiers();
        });

        float scaleY = 1.0f;
        if (auto* tr = owner->GetComponent<TransformComponent>())
        {
            scaleY = std::max(0.0001f, tr->GetScale().y);
        }
        auto* animator = owner->GetComponent<AnimatorComponent>();
        const float rootDeltaY = animator ? animator->GetRootBoneLocalDeltaY() : 0.0f;

        for (const auto& mod : m_config->colliderModifiers)
        {
            if (m_timer < mod.startTime || m_timer > mod.endTime || mod.colliderTag.empty()) continue;
            const std::wstring wTag = HEIN::StringUtils::ToWString(mod.colliderTag);

            ColliderRuntimeModifier runtimeMod;
            runtimeMod.hasOverride = true;
            runtimeMod.enabled = mod.enableCollider;
            runtimeMod.heightScale = mod.heightScale;
            runtimeMod.radiusScale = mod.radiusScale;
            runtimeMod.offsetDelta = mod.offsetDelta;
            if (mod.followRootMotionY)
            {
                runtimeMod.offsetDelta.y += rootDeltaY;
            }
            if (std::abs(mod.heightScale - 1.0f) > 0.001f)
            {
                float baseHeight = 0.0f;
                float baseRadius = 0.0f;
                bool foundMetrics = false;
                owner->ForEachComponent<ICollisionShapeProvider>([&](ICollisionShapeProvider* provider)
                {
                    if (!foundMetrics && provider && provider->TryGetBaseCapsuleMetrics(wTag, baseHeight, baseRadius))
                    {
                        foundMetrics = true;
                    }
                });
                if (foundMetrics)
                {
                    const float newHeight = baseHeight * mod.heightScale;
                    runtimeMod.offsetDelta.y += (0.5f * (baseHeight - newHeight)) / scaleY;
                }
            }

            owner->ForEachComponent<ICollisionShapeProvider>([&](ICollisionShapeProvider* provider)
            {
                if (provider) provider->ApplyRuntimeModifierByTag(wTag, runtimeMod);
            });
        }
    }

    bool isBlockState = m_config->IsBlockState();
    if (isBlockState && blackboard && blackboard->CanGuard())
    {
        blackboard->blockActiveTimer += deltaTime;

        if (blackboard->isBlockBroken)
        {
            auto itStop = m_config->transitions.find("OnStop");
            if (itStop != m_config->transitions.end())
            {
                stateMachine->ChangeState(itStop->second.targetState, itStop->second.blendDuration);
                return;
            }
        }
    }

    // Combo 6-Permutation 3-Hit Continuation:
    // Only carry on to the 2nd and 3rd combo swings when the current attack lands (lastAttackHit == true).
    // If the attack misses, let this swing finish and return to Idle to chase the target.
    if (blackboard && blackboard->UsesMultiParryStagger() && blackboard->lastAttackHit && m_config->isAttack && m_config->stateName.find("Combo") == 0 && !m_isInWindupPause)
    {
        if (blackboard->comboIndex + 1 < static_cast<int>(blackboard->activeComboSequence.size()))
        {
            float comboChainTime = m_actualDuration * 0.78f;
            if (m_timer >= comboChainTime)
            {
                stateMachine->ChangeState(blackboard->activeComboSequence[blackboard->comboIndex + 1], 0.18f);
                m_hasQueuedTransition = false;
                return;
            }
        }
    }

    // Queued transition from input buffering
    if (m_hasQueuedTransition)
    {
        bool hitValid = (!m_queuedTransition.requireHit) || (blackboard && blackboard->lastAttackHit);
        float triggerTime = m_queuedTransition.hasExitTime ? m_actualDuration : m_queuedTransition.windowStart;
        if (hitValid && (m_queuedTransition.canInterrupt || m_timer >= triggerTime))
        {
            stateMachine->ChangeState(m_queuedTransition.targetState, m_queuedTransition.blendDuration);
            m_hasQueuedTransition = false;
            return;
        }
    }

    // Death state plays once and remains clamped at the final fallen frame (never transitions to Idle or cancelled)
    if (m_config->IsDeathState())
    {
        return;
    }

    // Helper: transition cleanly into Land (or fallback to movement/Idle if the actor defines no Land state).
    auto tryTransitionToLand = [&]() -> bool
    {
        if (blackboard)
        {
            blackboard->airJumpsUsed = 0;
            blackboard->ungroundedTimer = 0.0f;
        }
        auto itLand = m_config->transitions.find("OnLand");
        if (itLand != m_config->transitions.end() && stateMachine->HasState(itLand->second.targetState))
        {
            stateMachine->ChangeState(itLand->second.targetState, itLand->second.blendDuration);
            return true;
        }
        if (stateMachine->HasState("Land"))
        {
            stateMachine->ChangeState("Land", 0.08f);
            return true;
        }
        if (blackboard && (blackboard->localMoveIntent.LengthSquared() > 0.1f || blackboard->moveIntent.LengthSquared() > 0.1f))
        {
            if (TryDirectionalMoveTransition(owner, stateMachine, m_config, blackboard))
            {
                return true;
            }
        }
        stateMachine->ChangeState("Idle", 0.12f);
        return true;
    };

    // Helper: transition cleanly into Fall if the actor defines a Fall state.
    auto tryTransitionToFall = [&]() -> bool
    {
        auto itFall = m_config->transitions.find("OnFall");
        if (itFall != m_config->transitions.end() && stateMachine->HasState(itFall->second.targetState))
        {
            stateMachine->ChangeState(itFall->second.targetState, itFall->second.blendDuration);
            return true;
        }
        if (stateMachine->HasState("Fall"))
        {
            stateMachine->ChangeState("Fall", 0.12f);
            return true;
        }
        return false;
    };

    // Airborne Jump takeoff: wait past takeoff grace before checking touchdown, and enter Fall if still mid-air when Jump ends.
    if (m_config->IsJumpState() && blackboard)
    {
        constexpr float kJumpTakeoffGrace = 0.12f;
        if (m_timer >= kJumpTakeoffGrace && blackboard->isGrounded)
        {
            tryTransitionToLand();
            return;
        }
        if (m_timer >= m_actualDuration && !blackboard->isGrounded)
        {
            tryTransitionToFall();
            // Never return to ground locomotion while still in mid-air.
            return;
        }
    }

    // Airborne Fall loop: stay in full-body Fall pose until grounded, then transition straight into Land.
    if (m_config->IsFallState())
    {
        if (blackboard && blackboard->isGrounded)
        {
            tryTransitionToLand();
        }
        return;
    }

    // Ledge drop from any looping ground locomotion state: enter Fall only after brief debounce and real downward fall speed.
    if (IsLocomotionDrivenState(*m_config) && blackboard)
    {
        if (!blackboard->isGrounded)
        {
            blackboard->ungroundedTimer += deltaTime;
            constexpr float kFallDebounceSeconds = 0.14f;
            constexpr float kMinFallVelocityY = -10.0f;
            const auto* rb = owner ? owner->GetComponent<RigidBodyComponent>() : nullptr;
            const bool isFallingDownward = (!rb || rb->GetVelocity().y <= kMinFallVelocityY);
            if (blackboard->ungroundedTimer >= kFallDebounceSeconds && isFallingDownward)
            {
                if (tryTransitionToFall())
                {
                    return;
                }
            }
        }
        else
        {
            blackboard->ungroundedTimer = 0.0f;
        }
    }

    // Movement cancellation for non-looping states (e.g. holding W cancels attack recovery window)
    // Dodge, Stun, Block, and airborne Jump states must NOT be movement-cancelled; transitions with hasExitTime must wait for exit time
    bool isStun = m_config->IsStunState();
    bool isAirborne = m_config->IsAirborneState();
    if (!m_config->isLooping && !isDodge && !isStun && !isBlock && !isAirborne && blackboard && blackboard->moveIntent.LengthSquared() > 0.1f)
    {
        auto itMove = m_config->transitions.find("OnMove");
        if (itMove != m_config->transitions.end())
        {
            const auto& t = itMove->second;
            if (!t.hasExitTime && (t.canInterrupt || (m_timer >= t.windowStart && m_timer <= t.windowEnd)))
            {
                stateMachine->ChangeState(t.targetState, t.blendDuration);
                return;
            }
        }
    }

    // Automatic Exit Time / Timeout transitions for non-looping states (Attacks, Dodge)
    if (!m_config->isLooping && m_timer >= m_actualDuration)
    {
        // Combo 3-hit permutation fallback at clip end ONLY if the current attack landed (lastAttackHit == true)
        if (blackboard && blackboard->UsesMultiParryStagger() && blackboard->lastAttackHit && m_config->stateName.find("Combo") == 0 && !blackboard->activeComboSequence.empty())
        {
            if (blackboard->comboIndex + 1 < static_cast<int>(blackboard->activeComboSequence.size()))
            {
                stateMachine->ChangeState(blackboard->activeComboSequence[blackboard->comboIndex + 1], 0.18f);
                return;
            }
        }

        // Check if a combo hit-confirmed transition should trigger
        bool hitConfirmed = (blackboard != nullptr && blackboard->lastAttackHit);
        if (hitConfirmed)
        {
            for (const auto& [key, t] : m_config->transitions)
            {
                if (t.requireHit && (t.hasExitTime || key == "OnNextCombo" || t.triggerEvent == "OnNextCombo"))
                {
                    if (blackboard && blackboard->UsesMultiParryStagger() && m_config->stateName.find("Combo") == 0)
                    {
                        continue; // Handled by 3-hit permutation logic above
                    }
                    stateMachine->ChangeState(t.targetState, t.blendDuration);
                    return;
                }
            }
        }

        // If moving when animation concludes, prefer directional movement over Idle
        if (blackboard && (blackboard->localMoveIntent.LengthSquared() > 0.1f || (!isDodge && !isBlock && blackboard->moveIntent.LengthSquared() > 0.1f)))
        {
            if (TryDirectionalMoveTransition(owner, stateMachine, m_config, blackboard))
            {
                return;
            }
        }

        for (const auto& [key, t] : m_config->transitions)
        {
            bool isAutoExit = t.triggerEvent.empty() || key == "Exit" || key == "OnFinished" || key == "OnStop";
            if (!t.requireHit && isAutoExit && (t.hasExitTime || key == "OnFinished" || key == "OnStop" || key == "Exit"))
            {
                stateMachine->ChangeState(t.targetState, t.blendDuration);
                return;
            }
        }

        // Default fallback: return to Idle
        stateMachine->ChangeState("Idle", 0.2f);
        return;
    }

    // Directional auto-transitions for looping movement states
    if (m_config->isLooping && !isBlock && blackboard)
    {
        if (m_config->moveSpeed <= 0.001f) // Idle-like
        {
            if (blackboard->moveIntent.LengthSquared() > 0.1f)
            {
                if (TryDirectionalMoveTransition(owner, stateMachine, m_config, blackboard))
                {
                    return;
                }
            }
        }
        else // Walk / Run-like
        {
            if (blackboard->moveIntent.LengthSquared() <= 0.01f)
            {
                m_stopDebounceTimer += deltaTime;
                if (m_stopDebounceTimer >= 0.08f)
                {
                    auto it = m_config->transitions.find("OnStop");
                    if (it != m_config->transitions.end())
                    {
                        stateMachine->ChangeState(it->second.targetState, it->second.blendDuration);
                        return;
                    }
                }
            }
            else
            {
                m_stopDebounceTimer = 0.0f;
                if (TryDirectionalMoveTransition(owner, stateMachine, m_config, blackboard))
                {
                    return;
                }
            }
        }
    }
}

void HEIN::UniversalCombatState::OnExit(Actor* owner, CombatStateMachineComponent* /*stateMachine*/)
{
    m_hasQueuedTransition = false;
    m_isInWindupPause = false;
    m_isWeaponHitboxActive = false;
    m_hasSpawnedShockwave = false;

    if (owner)
    {
        owner->ForEachComponent<ICollisionShapeProvider>([](ICollisionShapeProvider* provider)
        {
            if (provider) provider->ClearRuntimeModifiers();
        });
    }

    if (owner)
    {
        owner->SetLocalTimeScale(1.0f);
        if (auto* animator = owner->GetComponent<AnimatorComponent>())
        {
            animator->SetKeepStanceInAction(false);
        }
    }

    auto* health = owner->GetComponent<HealthComponent>();
    if (health)
    {
        health->SetGameplayInvincible(false);
    }
    m_isBackstep = false;
    auto* blackboard = owner->GetComponent<CombatBlackBoard>();
    if (blackboard)
    {
        blackboard->keepFacingTargetOnDodge = false;
        blackboard->isMovementDirectionLocked = false;
        blackboard->isAttacking = false;
        blackboard->isJumping = false;
    }

    if (m_config && m_config->IsBlockState())
    {
        if (owner)
        {
            auto* bb = owner->GetComponent<CombatBlackBoard>();
            if (bb && bb->CanGuard())
            {
                bb->parryLockoutTimer = 0.35f;
            }
        }
    }
}

bool HEIN::UniversalCombatState::HandleMessage(Actor* owner, CombatStateMachineComponent* stateMachine, Message::MessageID messageID)
{
    if (!m_config) return false;

    std::string eventName = "";
    std::string fallbackEventName = "";

    auto* blackboard = owner ? owner->GetComponent<CombatBlackBoard>() : nullptr;

    switch (messageID)
    {
    case GameplayMessage::COMBAT_ACTION_ATTACK:
    {
        if (blackboard && blackboard->CanGuard() && blackboard->guardCounterWindowTimer > 0.0f)
        {
            eventName = "OnGuardCounter";
            fallbackEventName = "OnAttack";
            blackboard->guardCounterWindowTimer = 0.0f;
        }
        else if (blackboard && blackboard->localMoveIntent.z > 0.5f)
        {
            eventName = "OnForwardAttack";
            fallbackEventName = "OnAttack";
        }
        else if (blackboard && blackboard->localMoveIntent.z < -0.5f)
        {
            eventName = "OnBackAttack";
            fallbackEventName = "OnAttack";
        }
        else
        {
            eventName = "OnAttack";
            fallbackEventName = "OnNextCombo";
        }
        break;
    }

    case GameplayMessage::COMBAT_ACTION_DODGE:
        eventName = "OnDodge";
        break;

    case GameplayMessage::COMBAT_ACTION_BLOCK:
        eventName = "OnBlock";
        break;

    case GameplayMessage::COMBAT_STOP_BLOCK:
        eventName = "OnStopBlock";
        fallbackEventName = "OnStop";
        break;

    case GameplayMessage::COMBAT_ACTION_HEAVY_ATTACK:
        eventName = "OnHeavyAttack";
        fallbackEventName = "OnAttack";
        break;

    case Message::DAMAGE_DEALT:
        if (blackboard) blackboard->lastAttackHit = true;
        eventName = "OnHit";
        fallbackEventName = "OnNextCombo";
        break;

    case GameplayMessage::COMBAT_HIT_STUN:
        eventName = "OnStun";
        fallbackEventName = "OnHit";
        break;

    case GameplayMessage::COMBAT_ACTION_JUMP:
        eventName = "OnJump";
        break;

    default:
        return false;
    }

    auto TryTransition = [&](const TransitionData& rawT) -> bool
    {
        TransitionData t = rawT;

        // Dynamic 6-Permutation Combo Routing (123, 132, 213, 231, 312, 321)
        if (blackboard && blackboard->UsesMultiParryStagger() && t.targetState.find("Combo") == 0)
        {
            if (!m_config->isAttack)
            {
                // Entering combo opener from Idle / Walk / Dodge
                if (blackboard->activeComboSequence.empty() || blackboard->comboIndex > 0)
                {
                    blackboard->RollNextBossComboPattern();
                }
                t.targetState = blackboard->activeComboSequence[0];
            }
            else if (m_config->stateName.find("Combo") == 0)
            {
                // Chaining to next combo swing in sequence
                if (blackboard->activeComboSequence.empty())
                {
                    blackboard->RollNextBossComboPattern();
                }
                if (blackboard->comboIndex + 1 < static_cast<int>(blackboard->activeComboSequence.size()))
                {
                    t.targetState = blackboard->activeComboSequence[blackboard->comboIndex + 1];
                    t.canInterrupt = false;
                    t.requireHit = true;
                    t.windowStart = m_actualDuration * 0.75f;
                }
                else
                {
                    // Currently on the 3rd (final) hit of the permutation; do not chain to a 4th hit
                    return false;
                }
            }
        }

        if (t.requireHit && (!blackboard || !blackboard->lastAttackHit))
        {
            return false;
        }

        // Dynamic quick-slot spell override via generic EquipmentLoadoutComponent (or legacy CombatBlackBoard::spellLoadout)
        if (!m_config->isAttack && (eventName == "OnAttack" || eventName == "OnForwardAttack" || eventName == "OnBackAttack"))
        {
            if (auto* loadout = stateMachine->GetOwner() ? stateMachine->GetOwner()->GetComponent<EquipmentLoadoutComponent>() : nullptr)
            {
                loadout->ResolveAttackStateOverride(eventName, t.targetState);
                if (loadout->IsStateOnCooldown(t.targetState))
                {
                    return false;
                }
            }
        }

        if (const StateConfig* targetCfg = stateMachine->GetStateConfig(t.targetState))
        {
            if (targetCfg->manaCost > 0.0f && blackboard && blackboard->useMana && !blackboard->HasAvailableMana(targetCfg->manaCost))
            {
                blackboard->insufficientManaFlashTimer = 0.55f;
                return false;
            }
            if (targetCfg->staminaCost > 0.0f && blackboard && blackboard->useStamina && !blackboard->HasAvailableStamina())
            {
                return false;
            }
        }

        // If the transition has exit time and cannot interrupt early:
        // Do NOT cut the animation off mid-state! Buffer it so it fires when the state completes.
        float triggerTime = t.hasExitTime ? m_actualDuration : t.windowStart;
        if (!t.canInterrupt && m_timer < triggerTime)
        {
            m_queuedTransition = t;
            m_hasQueuedTransition = true;
            return true;
        }

        // Within valid combo window or allowed to interrupt immediately:
        if (t.canInterrupt || (m_timer >= triggerTime && m_timer <= t.windowEnd))
        {
            stateMachine->ChangeState(t.targetState, t.blendDuration);
            m_hasQueuedTransition = false;
            return true;
        }

        // If pressed before triggerTime, queue it to fire when the window opens:
        if (m_timer < triggerTime)
        {
            m_queuedTransition = t;
            m_hasQueuedTransition = true;
            return true;
        }
        return false;
    };

    // Direct key match in transitions map
    auto it = m_config->transitions.find(eventName);
    if (it != m_config->transitions.end())
    {
        if (TryTransition(it->second)) return true;
    }

    // Fallback key match (e.g. OnForwardAttack -> OnAttack, or OnAttack -> OnNextCombo)
    if (!fallbackEventName.empty())
    {
        auto itFb = m_config->transitions.find(fallbackEventName);
        if (itFb != m_config->transitions.end())
        {
            if (TryTransition(itFb->second)) return true;
        }
    }

    // Match against triggerEvent field
    for (const auto& [key, t] : m_config->transitions)
    {
        if (t.triggerEvent == eventName || (!fallbackEventName.empty() && t.triggerEvent == fallbackEventName))
        {
            if (TryTransition(t)) return true;
        }
    }

    return false;
}
} // namespace HEIN
