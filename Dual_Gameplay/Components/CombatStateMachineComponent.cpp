#include "pch.h"
#include "CombatStateMachineComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "States/CombatStates.h"
#include "States/ICombatState.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/System/ColliderPrimitives.h"
#include "../../External/Engine/Components/DamageDealerComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Message/Messenger.h"
#include "../../External/Engine/Assets/AssetRegistry.h"
#if HEIN_WITH_EDITOR
#include "ImGui/imgui.h"
#include "ImGui/imNodes.h"
#endif
#include <filesystem>
#include <fstream>

namespace HEIN
{
    static std::string CombatStateTypeToString(CombatStateType type)
    {
        switch (type)
        {
        case CombatStateType::Attack: return "Attack";
        case CombatStateType::ComboFinisher: return "ComboFinisher";
        case CombatStateType::Block: return "Block";
        case CombatStateType::Dodge: return "Dodge";
        case CombatStateType::Stun: return "Stun";
        case CombatStateType::Jump: return "Jump";
        case CombatStateType::GuardCounter: return "GuardCounter";
        case CombatStateType::Death: return "Death";
        case CombatStateType::Fall: return "Fall";
        case CombatStateType::Land: return "Land";
        default: return "Normal";
        }
    }

    static CombatStateType StringToCombatStateType(const std::string& str)
    {
        if (str == "Attack") return CombatStateType::Attack;
        if (str == "ComboFinisher") return CombatStateType::ComboFinisher;
        if (str == "Block") return CombatStateType::Block;
        if (str == "Dodge") return CombatStateType::Dodge;
        if (str == "Stun") return CombatStateType::Stun;
        if (str == "Jump") return CombatStateType::Jump;
        if (str == "GuardCounter") return CombatStateType::GuardCounter;
        if (str == "Death") return CombatStateType::Death;
        if (str == "Fall") return CombatStateType::Fall;
        if (str == "Land") return CombatStateType::Land;
        return CombatStateType::Normal;
    }

    static std::string StateEffectTypeToString(StateEffectType type)
    {
        switch (type)
        {
        case StateEffectType::Shockwave: return "Shockwave";
        case StateEffectType::CameraShake: return "CameraShake";
        case StateEffectType::SoundCue: return "SoundCue";
        case StateEffectType::VFX: return "VFX";
        case StateEffectType::Projectile: return "Projectile";
        case StateEffectType::ResetWeaponSwing: return "ResetWeaponSwing";
        default: return "Shockwave";
        }
    }

    static StateEffectType StringToStateEffectType(const std::string& str)
    {
        if (str == "CameraShake") return StateEffectType::CameraShake;
        if (str == "SoundCue") return StateEffectType::SoundCue;
        if (str == "VFX") return StateEffectType::VFX;
        if (str == "Projectile") return StateEffectType::Projectile;
        if (str == "ResetWeaponSwing") return StateEffectType::ResetWeaponSwing;
        return StateEffectType::Shockwave;
    }

    static nlohmann::json SerializeStateEffectConfig(const StateEffectConfig& eff)
    {
        nlohmann::json effJson;
        effJson["type"] = StateEffectTypeToString(eff.type);
        effJson["triggerTime"] = eff.triggerTime;
        if (eff.type == StateEffectType::Shockwave)
        {
            effJson["radius"] = eff.radius;
            effJson["duration"] = eff.duration;
            effJson["damage"] = eff.damage;
            effJson["knockbackForce"] = eff.knockbackForce;
            effJson["forwardOffset"] = eff.forwardOffset;
            effJson["isGroundOnly"] = eff.isGroundOnly;
        }
        else if (eff.type == StateEffectType::CameraShake)
        {
            effJson["shakeIntensity"] = eff.shakeIntensity;
            effJson["shakeDuration"] = eff.shakeDuration;
        }
        else if (eff.type == StateEffectType::VFX)
        {
            effJson["assetKey"] = eff.assetKey;
            effJson["vfxAssetPath"] = eff.vfxAssetPath;
            effJson["vfxOverrideColor"] = eff.vfxOverrideColor;
            effJson["vfxColorTint"] = { eff.vfxColorTint.x, eff.vfxColorTint.y, eff.vfxColorTint.z, eff.vfxColorTint.w };
            effJson["vfxFollowOwner"] = eff.vfxFollowOwner;
            effJson["vfxUseOwnerForward"] = eff.vfxUseOwnerForward;
            effJson["vfxRepeatInterval"] = eff.vfxRepeatInterval;
            effJson["vfxIntensity"] = eff.vfxIntensity;
            effJson["vfxLocalOffset"] = { eff.vfxLocalOffset.x, eff.vfxLocalOffset.y, eff.vfxLocalOffset.z };
            effJson["vfxLocalRotationDeg"] = { eff.vfxLocalRotationDeg.x, eff.vfxLocalRotationDeg.y, eff.vfxLocalRotationDeg.z };
        }
        else if (eff.type == StateEffectType::Projectile)
        {
            effJson["projectileSpeed"] = eff.projectileSpeed;
            effJson["projectileRadius"] = eff.projectileRadius;
            effJson["projectileDamage"] = eff.projectileDamage;
            effJson["projectileKnockback"] = eff.projectileKnockback;
            effJson["projectileLifetime"] = eff.projectileLifetime;
            effJson["projectileGravityScale"] = eff.projectileGravityScale;
            effJson["projectileHomingTurnRate"] = eff.projectileHomingTurnRate;
            effJson["projectileExplosionRadius"] = eff.projectileExplosionRadius;
            effJson["projectileCount"] = eff.projectileCount;
            effJson["projectileSpreadAngle"] = eff.projectileSpreadAngle;
            effJson["projectileSocket"] = eff.projectileSocket;
            effJson["projectileColor"] = { eff.projectileColor.x, eff.projectileColor.y, eff.projectileColor.z, eff.projectileColor.w };
            effJson["assetKey"] = eff.assetKey;
            effJson["projectileModelPath"] = eff.projectileModelPath;
            effJson["projectileModelScale"] = eff.projectileModelScale;
            effJson["projectileSpinAxisSpeedDeg"] = { eff.projectileSpinAxisSpeedDeg.x, eff.projectileSpinAxisSpeedDeg.y, eff.projectileSpinAxisSpeedDeg.z };
            effJson["projectileVFXAssetPath"] = eff.projectileVFXAssetPath;
            effJson["projectileOverrideVFXColor"] = eff.projectileOverrideVFXColor;
            effJson["projectileHeadVFXCue"] = eff.projectileHeadVFXCue;
            effJson["projectileFlightVFXCue"] = eff.projectileFlightVFXCue;
            effJson["projectileFlightVFXInterval"] = eff.projectileFlightVFXInterval;
            effJson["projectileImpactVFXCue"] = eff.projectileImpactVFXCue;
            effJson["projectilePortalVFXCue"] = eff.projectilePortalVFXCue;
            effJson["projectileExplodeOnGround"] = eff.projectileExplodeOnGround;
            effJson["projectileSkyBarrage"] = eff.projectileSkyBarrage;
            effJson["projectileBarrageDelayStep"] = eff.projectileBarrageDelayStep;
            effJson["projectileBarrageHeight"] = eff.projectileBarrageHeight;
            effJson["projectileBarrageScatterRadius"] = eff.projectileBarrageScatterRadius;
            effJson["projectileBarrageForwardDist"] = eff.projectileBarrageForwardDist;
            effJson["projectileBarrageAngleDeg"] = eff.projectileBarrageAngleDeg;
        }
        else
        {
            effJson["assetKey"] = eff.assetKey;
        }
        return effJson;
    }

    static nlohmann::json SerializeStateConfigToJSON(const StateConfig& cfg)
    {
        nlohmann::json stateJson;
        stateJson["name"] = cfg.stateName;
        stateJson["type"] = cfg.stateType;
        stateJson["animationName"] = cfg.animationName;
        stateJson["secondaryAnimationName"] = cfg.secondaryAnimationName;
        stateJson["useLocomotionBase"] = cfg.useLocomotionBase;
        stateJson["overlayLoops"] = cfg.overlayLoops;
        stateJson["overlaySplitBone"] = cfg.overlaySplitBone;
        stateJson["moveSpeed"] = cfg.moveSpeed;
        stateJson["stateDuration"] = cfg.stateDuration;
        stateJson["turnSpeed"] = cfg.turnSpeed;
        stateJson["isLooping"] = cfg.isLooping;
        stateJson["isAttack"] = cfg.isAttack;
        stateJson["isBlock"] = cfg.isBlock;
        stateJson["isGuardCounter"] = cfg.isGuardCounter;
        stateJson["isDeath"] = cfg.isDeath;
        stateJson["lockMovementDirection"] = cfg.lockMovementDirection;
        stateJson["rotateToDodgeDirection"] = cfg.rotateToDodgeDirection;
        stateJson["snapYawOnDodgeEnter"] = cfg.snapYawOnDodgeEnter;
        stateJson["backstepUseHop"] = cfg.backstepUseHop;
        stateJson["backstepHopHeight"] = cfg.backstepHopHeight;
        stateJson["backstepSpeedMultiplier"] = cfg.backstepSpeedMultiplier;
        stateJson["backstepDuration"] = cfg.backstepDuration;
        stateJson["lockOnBackBehavior"] = static_cast<int>(cfg.lockOnBackBehavior);
        stateJson["backstepAnimationName"] = cfg.backstepAnimationName;
        stateJson["dodgeFwdAnimationName"] = cfg.dodgeFwdAnimationName;
        stateJson["dodgeBwdAnimationName"] = cfg.dodgeBwdAnimationName;
        stateJson["dodgeLeftAnimationName"] = cfg.dodgeLeftAnimationName;
        stateJson["dodgeRightAnimationName"] = cfg.dodgeRightAnimationName;
        stateJson["invincibilityStart"] = cfg.invincibilityStart;
        stateJson["invincibilityEnd"] = cfg.invincibilityEnd;
        stateJson["windupPauseStart"] = cfg.windupPauseStart;
        stateJson["windupPauseDuration"] = cfg.windupPauseDuration;
        stateJson["windupTimeScale"] = cfg.windupTimeScale;
        stateJson["strikeSpeedMultiplier"] = cfg.strikeSpeedMultiplier;
        stateJson["hitstopFrames"] = cfg.hitstopFrames;
        stateJson["hitboxStart"] = cfg.hitboxStart;
        stateJson["hitboxEnd"] = cfg.hitboxEnd;
        stateJson["combatStateType"] = CombatStateTypeToString(cfg.stateTypeEnum);
        stateJson["staminaCost"] = cfg.staminaCost;
        stateJson["manaCost"] = cfg.manaCost;
        stateJson["staminaRegenDelay"] = cfg.staminaRegenDelay;
        stateJson["staminaDamage"] = cfg.staminaDamage;
        stateJson["activeWeaponSlot"] = cfg.activeWeaponSlot;
        stateJson["comboPermutationStep"] = cfg.comboPermutationStep;
        stateJson["jumpHeight"] = cfg.jumpHeight;
        stateJson["keepStanceInAction"] = cfg.keepStanceInAction;
        stateJson["useDirectionalVariants"] = cfg.useDirectionalVariants;
        stateJson["animStartTime"] = cfg.animStartTime;
        stateJson["forceStunOnHit"] = cfg.forceStunOnHit;
        stateJson["enterImpulse"] = { cfg.enterImpulse.x, cfg.enterImpulse.y, cfg.enterImpulse.z };

        stateJson["colliderModifiers"] = nlohmann::json::array();
        for (const auto& mod : cfg.colliderModifiers)
        {
            nlohmann::json modJson;
            modJson["colliderTag"] = mod.colliderTag;
            modJson["startTime"] = mod.startTime;
            modJson["endTime"] = mod.endTime;
            modJson["enableCollider"] = mod.enableCollider;
            modJson["followRootMotionY"] = mod.followRootMotionY;
            modJson["heightScale"] = mod.heightScale;
            modJson["radiusScale"] = mod.radiusScale;
            modJson["offsetDelta"] = { mod.offsetDelta.x, mod.offsetDelta.y, mod.offsetDelta.z };
            stateJson["colliderModifiers"].push_back(modJson);
        }

        stateJson["effects"] = nlohmann::json::array();
        for (const auto& eff : cfg.effects)
        {
            stateJson["effects"].push_back(SerializeStateEffectConfig(eff));
        }

        stateJson["transitions"] = nlohmann::json::object();
        for (const auto& [eventKey, transition] : cfg.transitions)
        {
            stateJson["transitions"][eventKey] = {
                {"targetState", transition.targetState},
                {"blendDuration", transition.blendDuration},
                {"triggerEvent", transition.triggerEvent},
                {"hasExitTime", transition.hasExitTime},
                {"windowStart", transition.windowStart},
                {"windowEnd", transition.windowEnd},
                {"canInterrupt", transition.canInterrupt},
                {"requireHit", transition.requireHit}
            };
        }

        stateJson["comboAnimationNames"] = cfg.comboAnimationNames;
        stateJson["comboEndTimes"] = cfg.comboEndTimes;
        stateJson["comboWindowStarts"] = cfg.comboWindowStarts;
        stateJson["comboBlendDurations"] = cfg.comboBlendDurations;
        stateJson["comboExitBlendDuration"] = cfg.comboExitBlendDuration;
        return stateJson;
    }

CombatStateMachineComponent::CombatStateMachineComponent(Actor* owner) : IComponent(owner) {}

HEIN::CombatStateMachineComponent::~CombatStateMachineComponent()
{
    if (Messenger* msg = Messenger::GetInstance())
    {
        msg->UnRegisterObserver(this);
    }
}

void HEIN::CombatStateMachineComponent::Start()
{
    m_blackboard = m_owner ? m_owner->GetComponent<CombatBlackBoard>() : nullptr;
    m_health = m_owner ? m_owner->GetComponent<HealthComponent>() : nullptr;
    m_tracking = m_owner ? m_owner->GetComponent<FactionComponent>() : nullptr;

    if (Messenger* msg = Messenger::GetInstance())
    {
        msg->Register(m_owner->GetID(), this);
    }

    std::string startState = m_defaultStateName;
    if (startState.empty() || !m_states.contains(startState))
    {
        if (m_states.contains("Idle")) startState = "Idle";
        else if (!m_states.empty()) startState = m_states.begin()->first;
    }

    if (!startState.empty() && m_states.contains(startState))
    {
        m_currentState = nullptr;
        ChangeState(startState, 0.0f);
        ApplyPendingState();
    }
}

void HEIN::CombatStateMachineComponent::Update(float deltaTime)
{
    if (!m_simulationEnabled) return;

    float rawDt = (m_owner != nullptr && m_owner->GetUnscaledDeltaTime() > 0.0f)
        ? m_owner->GetUnscaledDeltaTime()
        : deltaTime;

    if (!m_health && m_owner) m_health = m_owner->GetComponent<HealthComponent>();
    if (m_health && m_health->isDead() && m_currentStateName != "Death" && m_states.contains("Death"))
    {
        m_messageBuffer.clear();
        ChangeState("Death", 0.15f);
        ApplyPendingState();
        return;
    }

    ApplyPendingState();
    ProcessBuffer(rawDt);

    if (m_pendingState != nullptr)
    {
        ApplyPendingState();
    }

    if (m_currentState)
    {
        m_currentState->Update(m_owner, this, deltaTime);
    }

    if (m_pendingState != nullptr)
    {
        ApplyPendingState();
    }

    const StateConfig* activeCfg = GetCurrentStateConfig();
    const std::string& activeSlot = activeCfg ? activeCfg->activeWeaponSlot : std::string();
    const size_t childCount = m_owner ? m_owner->GetChildren().size() : 0;
    if (!m_hasSyncedSlotFilter || activeSlot != m_lastSyncedSlotFilter || childCount != m_lastSyncedChildCount)
    {
        SyncWeaponSlotFilters(activeSlot);
    }

    const bool hitboxActive = IsWeaponHitboxActive();
    if (!m_hasNotifiedWeaponState || hitboxActive != m_lastNotifiedWeaponActive)
    {
        m_hasNotifiedWeaponState = true;
        m_lastNotifiedWeaponActive = hitboxActive;
        if (m_owner)
        {
            Messenger::Dispatch(
                m_owner->GetID(),
                hitboxActive ? Message::HITBOX_ACTIVATE : Message::HITBOX_DEACTIVATE
            );
        }
    }

    if (!m_blackboard && m_owner) m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
    HEIN::CombatBlackBoard* blackboard = m_blackboard;

    if (blackboard && blackboard->UsesMultiParryStagger())
    {
        if (blackboard->parryDecayTimer > 0.0f)
        {
            blackboard->parryDecayTimer -= deltaTime;
            if (blackboard->parryDecayTimer <= 0.0f)
            {
                blackboard->parryDecayTimer = 0.0f;
                blackboard->currentParryCount = 0;
            }
        }
    }

    if (blackboard)
    {
        if (blackboard->useStamina)
        {
            if (blackboard->CanGuard() && IsBlocking())
            {
                // blockActiveTimer is already ticked once per frame in UniversalCombatState::Update.
                if (blackboard->blockCooldownTimer <= 0.0f && blackboard->currentStamina < blackboard->maxStamina)
                {
                    blackboard->currentStamina = std::min(
                        blackboard->maxStamina,
                        blackboard->currentStamina + blackboard->blockHeldRecoveryRate * deltaTime
                    );
                }
            }
            else
            {
                if (blackboard->CanGuard())
                {
                    blackboard->blockActiveTimer = 0.0f;
                }

                // Do NOT regenerate stamina while actively Dodging, Attacking, Jumping, or Staggered
                const bool isStaminaRegenLocked = (blackboard->currentStance == CombatStance::Dodging) ||
                                                  (blackboard->currentStance == CombatStance::Jumping) ||
                                                  blackboard->isJumping ||
                                                  IsAttacking() ||
                                                  (blackboard->currentStance == CombatStance::Staggered);

                if (!isStaminaRegenLocked)
                {
                    const bool isActivelySprinting = blackboard->isSprinting &&
                                                     blackboard->CanSprint() &&
                                                     (blackboard->moveIntent.LengthSquared() > 0.01f) &&
                                                     (blackboard->sprintStaminaDrainPerSec > 0.0f);
                    if (isActivelySprinting)
                    {
                        blackboard->currentStamina = std::max(
                            0.0f,
                            blackboard->currentStamina - blackboard->sprintStaminaDrainPerSec * deltaTime
                        );
                        blackboard->staminaRegenTimer = (blackboard->currentStamina <= 0.0f)
                            ? blackboard->exhaustedRegenDelay
                            : blackboard->baseStaminaRegenDelay;
                        if (blackboard->currentStamina <= 0.0f)
                        {
                            // Latch sprint exhausted so holding Shift drops cleanly into normal walk until stamina recovers.
                            blackboard->isSprintExhausted = true;
                            blackboard->isSprinting = false;
                        }
                    }
                    else
                    {
                        if (blackboard->isSprinting && !blackboard->CanSprint())
                        {
                            blackboard->isSprinting = false;
                        }
                        if (blackboard->staminaRegenTimer > 0.0f)
                        {
                            blackboard->staminaRegenTimer = std::max(0.0f, blackboard->staminaRegenTimer - deltaTime);
                        }

                        if (blackboard->staminaRegenTimer <= 0.0f && blackboard->currentStamina < blackboard->maxStamina)
                        {
                            blackboard->currentStamina = std::min(
                                blackboard->maxStamina,
                                blackboard->currentStamina + blackboard->staminaRecoveryRate * deltaTime
                            );

                            if (blackboard->CanGuard() && blackboard->currentStamina >= 30.0f)
                            {
                                blackboard->isBlockBroken = false;
                            }
                        }
                        const float resumeThreshold = std::clamp(blackboard->sprintResumeStaminaThreshold, 0.0f, blackboard->maxStamina);
                        if (blackboard->isSprintExhausted && !blackboard->isBlockBroken && blackboard->currentStamina >= resumeThreshold)
                        {
                            blackboard->isSprintExhausted = false;
                        }
                    }
                }
            }
        }
        else
        {
            blackboard->currentStamina = blackboard->maxStamina;
        }

        // Notify listeners once when an actor enters zero-stamina movement lock.
        const bool isNowStaminaLocked = blackboard->IsMovementStaminaLocked();
        if (isNowStaminaLocked && !blackboard->wasMovementStaminaLocked && m_owner)
        {
            Messenger::Dispatch(m_owner->GetID(), GameplayMessage::COMBAT_STAMINA_EXHAUSTED);
        }
        blackboard->wasMovementStaminaLocked = isNowStaminaLocked;

        if (blackboard->CanGuard())
        {
            if (blackboard->blockCooldownTimer > 0.0f)
            {
                blackboard->blockCooldownTimer = std::max(0.0f, blackboard->blockCooldownTimer - deltaTime);
            }

            if (blackboard->parryLockoutTimer > 0.0f)
            {
                blackboard->parryLockoutTimer = std::max(0.0f, blackboard->parryLockoutTimer - deltaTime);
            }

            if (blackboard->guardCounterWindowTimer > 0.0f)
            {
                blackboard->guardCounterWindowTimer = std::max(0.0f, blackboard->guardCounterWindowTimer - deltaTime);
            }
        }

        if (blackboard->useMana)
        {
            if (blackboard->manaRegenTimer > 0.0f)
            {
                blackboard->manaRegenTimer = std::max(0.0f, blackboard->manaRegenTimer - deltaTime);
            }

            if (blackboard->manaRegenTimer <= 0.0f && blackboard->currentMana < blackboard->maxMana)
            {
                blackboard->currentMana = std::min(
                    blackboard->maxMana,
                    blackboard->currentMana + blackboard->manaRecoveryRate * deltaTime
                );
            }
        }

        if (blackboard->dodgeCooldownTimer > 0.0f)
        {
            blackboard->dodgeCooldownTimer -= deltaTime;
            if (blackboard->dodgeCooldownTimer < 0.0f) blackboard->dodgeCooldownTimer = 0.0f;
        }

        // FactionComponent is the sole source of truth for lock-on target state; refresh its spatial vector here.
        if (!m_tracking && m_owner) m_tracking = m_owner->GetComponent<HEIN::FactionComponent>();
        if (m_tracking && m_tracking->IsLockedOn())
        {
            m_tracking->RefreshTargetDirectionAndDistance();
        }
    }

    if (m_transitionPulseTimer > 0.0f)
    {
        m_transitionPulseTimer -= rawDt;
        if (m_transitionPulseTimer < 0.0f)
        {
            m_transitionPulseTimer = 0.0f;
        }
    }
}

void HEIN::CombatStateMachineComponent::LateUpdate(float /*deltaTime*/)
{
#if HEIN_WITH_EDITOR
    if (m_showNodeEditor)
    {
        RenderNodeGraph();
    }
    if (m_showStateDetailsEditor)
    {
        RenderStateDetailsWindow();
    }
#endif
}

bool HEIN::CombatStateMachineComponent::ChangeState(const std::string& stateName, float blendDuration)
{
    auto it = m_states.find(stateName);
    if (it != m_states.end())
    {
        m_pendingState = it->second.get();
        m_pendingBlendDuration = blendDuration;
        return true;
    }
    return false;
}

void HEIN::CombatStateMachineComponent::ApplyPendingState()
{
    if (m_pendingState == nullptr) return;

    std::string previousStateName = m_currentStateName;

    if (m_currentState != nullptr)
    {
        m_currentState->OnExit(m_owner, this);
    }

    m_currentState = m_pendingState;
    m_pendingState = nullptr;

    for (const auto& [name, statePtr] : m_states)
    {
        if (statePtr.get() == m_currentState)
        {
            m_currentStateName = name;
            break;
        }
    }

    if (m_currentState != nullptr)
    {
        // Inject the precise blend duration specific to the arrow that caused this transition
        m_currentState->OnEnter(m_owner, this, m_pendingBlendDuration);
    }

    const StateConfig* activeCfg = GetCurrentStateConfig();
    SyncWeaponSlotFilters(activeCfg ? activeCfg->activeWeaponSlot : std::string());

    if (!previousStateName.empty() && previousStateName != m_currentStateName)
    {
        m_lastTransitionFrom = previousStateName;
        m_lastTransitionTo = m_currentStateName;
        m_transitionPulseTimer = 0.65f;
    }
}

void HEIN::CombatStateMachineComponent::SyncWeaponSlotFilters(const std::string& activeSlot)
{
    m_hasSyncedSlotFilter = true;
    m_lastSyncedSlotFilter = activeSlot;
    m_lastSyncedChildCount = m_owner ? m_owner->GetChildren().size() : 0;

    if (!m_owner) return;
    if (auto* selfDD = m_owner->GetComponent<DamageDealerComponent>())
    {
        selfDD->SetActiveSlotFilter(activeSlot);
    }
    if (ActorManager* mgr = m_owner->GetActorManager())
    {
        for (ActorID childID : m_owner->GetChildren())
        {
            if (Actor* child = mgr->GetActor(childID))
            {
                if (auto* dd = child->GetComponent<DamageDealerComponent>())
                {
                    dd->SetActiveSlotFilter(activeSlot);
                }
            }
        }
    }
}

void HEIN::CombatStateMachineComponent::AddState(const StateConfig& config)
{
    m_stateConfigs[config.stateName] = config;
    m_states[config.stateName] = std::make_unique<UniversalCombatState>(&m_stateConfigs[config.stateName]);
    InvalidateNodeGraph();

    if (m_currentState == nullptr && m_pendingState == nullptr)
    {
        m_defaultStateName = config.stateName;
        ChangeState(config.stateName, 0.0f); // Instant snap on first frame spawn
    }
}

void HEIN::CombatStateMachineComponent::AddState(const std::string& stateName, std::unique_ptr<ICombatState> state, const StateConfig& config)
{
    m_stateConfigs[stateName] = config;
    m_states[stateName] = std::move(state);
    InvalidateNodeGraph();

    if (m_currentState == nullptr && m_pendingState == nullptr)
    {
        m_defaultStateName = stateName;
        ChangeState(stateName, 0.0f);
    }
}

void HEIN::CombatStateMachineComponent::RebuildAllStates()
{
    m_states.clear();
    m_currentState = nullptr;
    m_pendingState = nullptr;
    m_hasSyncedSlotFilter = false;
    m_hasNotifiedWeaponState = false;
    InvalidateNodeGraph();

    for (const auto& [name, config] : m_stateConfigs)
    {
        m_states[name] = std::make_unique<UniversalCombatState>(&config);
    }

    if (!m_defaultStateName.empty() && m_states.contains(m_defaultStateName))
    {
        ChangeState(m_defaultStateName, 0.0f);
        ApplyPendingState();
    }
}

void HEIN::CombatStateMachineComponent::OnMessageAccepted(Message::MessageID messageID)
{
    // Discard any incoming commands or input buffers while in Death state
    if (m_currentStateName == "Death")
    {
        return;
    }

    if (messageID == Message::DAMAGE_DEALT)
    {
        if (!m_blackboard && m_owner) m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
        if (m_blackboard)
        {
            m_blackboard->lastAttackHit = true;
        }
        if (m_currentState != nullptr)
        {
            m_currentState->HandleMessage(m_owner, this, messageID);
        }
        return;
    }

    if (messageID == GameplayMessage::COMBAT_HIT_STUN)
    {
        if (!m_health && m_owner) m_health = m_owner->GetComponent<HealthComponent>();
        if (m_health && m_health->isDead()) return;

        // Try transitioning via current state's transitions first if defined
        if (m_currentState != nullptr && m_currentState->HandleMessage(m_owner, this, messageID))
        {
            m_messageBuffer.clear();
            return;
        }

        // Default fallback: force transition to Stun state if registered
        auto itStun = m_states.find("Stun");
        if (itStun != m_states.end() && m_currentStateName != "Stun")
        {
            ChangeState("Stun", 0.02f);
            ApplyPendingState();
            m_messageBuffer.clear();
        }
        return;
    }

    if (messageID == GameplayMessage::COMBAT_ACTION_ATTACK ||
        messageID == GameplayMessage::COMBAT_ACTION_HEAVY_ATTACK ||
        messageID == GameplayMessage::COMBAT_ACTION_BLOCK ||
        messageID == GameplayMessage::COMBAT_STOP_BLOCK ||
        messageID == GameplayMessage::COMBAT_ACTION_DODGE ||
        messageID == GameplayMessage::COMBAT_ACTION_JUMP)
    {
        if (!m_blackboard && m_owner) m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
        HEIN::CombatBlackBoard* blackboard = m_blackboard;

        if (messageID == GameplayMessage::COMBAT_ACTION_ATTACK)
        {
            if (blackboard && blackboard->CanGuard() && !blackboard->HasAvailableStamina()) return;
        }
        if (messageID == GameplayMessage::COMBAT_ACTION_DODGE)
        {
            if (blackboard && blackboard->dodgeCooldownTimer > 0.0f) return;
            if (blackboard && blackboard->useStamina && !blackboard->HasAvailableStamina()) return;
        }
        if (messageID == GameplayMessage::COMBAT_ACTION_BLOCK)
        {
            if (blackboard && blackboard->CanGuard() && !blackboard->HasAvailableStamina()) return;
        }
        if (messageID == GameplayMessage::COMBAT_ACTION_JUMP)
        {
            // Block mid-air jumps unless the actor still has remaining air-jump budget.
            if (blackboard && (blackboard->isJumping || !blackboard->CanJump())) return;
            if (blackboard && blackboard->useStamina && !blackboard->HasAvailableStamina()) return;
        }

        m_messageBuffer.clear();
        m_messageBuffer.push_back(messageID);
        m_bufferTime = MAX_BUFFER_TIME;
    }
}

void HEIN::CombatStateMachineComponent::ProcessBuffer(float deltaTime)
{
    if (m_messageBuffer.empty()) return;

    m_bufferTime -= deltaTime;
    if (m_bufferTime <= 0.0f)
    {
        m_messageBuffer.clear();
        return;
    }

    Message::MessageID currentMessage = m_messageBuffer.front();
    if (currentMessage == GameplayMessage::COMBAT_ACTION_ATTACK ||
        currentMessage == GameplayMessage::COMBAT_ACTION_DODGE ||
        currentMessage == GameplayMessage::COMBAT_ACTION_JUMP)
    {
        if (!m_blackboard && m_owner) m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
        auto* blackboard = m_blackboard;
        if (currentMessage == GameplayMessage::COMBAT_ACTION_DODGE && blackboard && blackboard->dodgeCooldownTimer > 0.0f)
        {
            m_messageBuffer.clear();
            return;
        }
        if (currentMessage == GameplayMessage::COMBAT_ACTION_JUMP && blackboard &&
            (blackboard->isJumping || !blackboard->CanJump()))
        {
            m_messageBuffer.clear();
            return;
        }
        if (currentMessage == GameplayMessage::COMBAT_ACTION_ATTACK && blackboard && blackboard->CanGuard() && !blackboard->HasAvailableStamina())
        {
            m_messageBuffer.clear();
            return;
        }
        if ((currentMessage == GameplayMessage::COMBAT_ACTION_DODGE || currentMessage == GameplayMessage::COMBAT_ACTION_JUMP) &&
            blackboard && blackboard->useStamina && !blackboard->HasAvailableStamina())
        {
            m_messageBuffer.clear();
            return;
        }
    }

    if (m_currentState != nullptr)
    {
        bool wasHandled = m_currentState->HandleMessage(m_owner, this, currentMessage);
        if (wasHandled)
        {
            m_messageBuffer.clear();
        }
    }
}

bool HEIN::CombatStateMachineComponent::IsAttacking() const
{
    if (m_currentState != nullptr) return m_currentState->IsAttackState();
    return false;
}

bool HEIN::CombatStateMachineComponent::IsWeaponHitboxActive() const
{
    if (m_currentState != nullptr) return m_currentState->IsWeaponHitboxActive();
    return false;
}

int HEIN::CombatStateMachineComponent::GetCurrentHitstopFrames() const
{
    if (m_currentState != nullptr) return m_currentState->GetHitstopFrames();
    return 5;
}

bool HEIN::CombatStateMachineComponent::IsBlocking() const
{
    if (m_currentState != nullptr) return m_currentState->IsBlockState();
    return false;
}

bool HEIN::CombatStateMachineComponent::IsGuardCounter() const
{
    if (m_currentState != nullptr) return m_currentState->IsGuardCounterState();
    return false;
}

bool HEIN::CombatStateMachineComponent::IsInDeathState() const
{
    const StateConfig* cfg = GetCurrentStateConfig();
    return (m_currentState != nullptr && cfg != nullptr && cfg->IsDeathState());
}

bool HEIN::CombatStateMachineComponent::HasFinishedDeathAnimation() const
{
    if (!IsInDeathState()) return false;
    if (const auto* universal = dynamic_cast<const UniversalCombatState*>(m_currentState))
    {
        return universal->GetTimer() >= universal->GetActualDuration();
    }
    return true;
}

bool HEIN::CombatStateMachineComponent::LoadFromConfigFile(const std::string& path)
{
    const std::string resolved = AssetRegistry::ResolvePath(path);
    std::ifstream file(resolved);
    if (!file.is_open() && resolved != path)
    {
        file.open(path);
    }

    if (!file.is_open())
    {
        OutputDebugStringA(("Failed to open Combat Config file: " + path + "\n").c_str());
        return false;
    }

    try
    {
        nlohmann::json j;
        file >> j;
        if (j.is_object())
        {
            m_configPath = path;
            DeserializeStatesFromJSON(j);
            return true;
        }
    }
    catch (const std::exception& e)
    {
        OutputDebugStringA(("JSON parse error in Combat Config file: " + std::string(e.what()) + "\n").c_str());
    }

    return false;
}

bool HEIN::CombatStateMachineComponent::SaveToConfigFile(const std::string& path) const
{
    std::string targetPath = path.empty() ? m_configPath : path;
    if (targetPath.empty()) return false;

    std::error_code ec;
    const std::string writePath = AssetRegistry::ResolveWritePath(targetPath);
    std::filesystem::create_directories(std::filesystem::path(writePath).parent_path(), ec);

    std::ofstream file(writePath);
    if (!file.is_open()) return false;

    nlohmann::json data;
    data["defaultState"] = m_defaultStateName;
    data["states"] = nlohmann::json::array();

    for (const auto& [name, cfg] : m_stateConfigs)
    {
        data["states"].push_back(SerializeStateConfigToJSON(cfg));
    }

    file << data.dump(4);
    return true;
}

nlohmann::json HEIN::CombatStateMachineComponent::Serialize()
{
    nlohmann::json data = IComponent::Serialize();

    data["defaultState"] = m_defaultStateName;

    // MODULAR COMBAT ASSET ARCHITECTURE:
    // If a standalone combat asset (e.g. "Resources/Data/Combat/Knight_Combat.json") is bound,
    // only save the file reference path! This decouples scene layout from character combat tuning
    // and prevents auto-save from ever polluting combat configs with mid-fight runtime states.
    if (!m_configPath.empty())
    {
        data["ConfigPath"] = m_configPath;
        return data;
    }

    // Monolithic fallback (embeds states array if no standalone asset is used)
    data["states"] = nlohmann::json::array();
    for (const auto& [name, cfg] : m_stateConfigs)
    {
        data["states"].push_back(SerializeStateConfigToJSON(cfg));
    }
    return data;
}

void HEIN::CombatStateMachineComponent::Deserialize(const nlohmann::json& data)
{
    IComponent::Deserialize(data);

    m_stateConfigs.clear();

    // Modular asset loading: check for standalone ConfigPath
    if (data.contains("ConfigPath") && data["ConfigPath"].is_string())
    {
        std::string cfgPath = data["ConfigPath"].get<std::string>();
        if (!cfgPath.empty() && LoadFromConfigFile(cfgPath))
        {
            if (data.contains("defaultState") && data["defaultState"].is_string())
            {
                m_defaultStateName = data["defaultState"].get<std::string>();
            }
            return;
        }
    }

    // Legacy / Monolithic fallback: parse inline states from scene JSON
    DeserializeStatesFromJSON(data);
}

void HEIN::CombatStateMachineComponent::DeserializeStatesFromJSON(const nlohmann::json& data)
{
    m_stateConfigs.clear();

    if (data.contains("defaultState") && data["defaultState"].is_string())
    {
        m_defaultStateName = data["defaultState"].get<std::string>();
    }

    if (data.contains("states") && data["states"].is_array())
    {
        for (const auto& stateJson : data["states"])
        {
            StateConfig cfg;

            if (stateJson.contains("name")) cfg.stateName = stateJson["name"].get<std::string>();
            if (stateJson.contains("type")) cfg.stateType = stateJson["type"].get<std::string>();
            if (stateJson.contains("animationName")) cfg.animationName = stateJson["animationName"].get<std::string>();
            if (stateJson.contains("secondaryAnimationName")) cfg.secondaryAnimationName = stateJson["secondaryAnimationName"].get<std::string>();
            if (stateJson.contains("useLocomotionBase")) cfg.useLocomotionBase = stateJson["useLocomotionBase"].get<bool>();
            if (stateJson.contains("overlayLoops")) cfg.overlayLoops = stateJson["overlayLoops"].get<bool>();
            if (stateJson.contains("overlaySplitBone") && stateJson["overlaySplitBone"].is_string()) cfg.overlaySplitBone = stateJson["overlaySplitBone"].get<std::string>();
            if (stateJson.contains("moveSpeed")) cfg.moveSpeed = stateJson["moveSpeed"].get<float>();
            if (stateJson.contains("stateDuration")) cfg.stateDuration = stateJson["stateDuration"].get<float>();
            if (stateJson.contains("turnSpeed")) cfg.turnSpeed = stateJson["turnSpeed"].get<float>();
            if (stateJson.contains("isLooping")) cfg.isLooping = stateJson["isLooping"].get<bool>();
            if (stateJson.contains("isAttack")) cfg.isAttack = stateJson["isAttack"].get<bool>();
            if (cfg.stateName == "OneHand" || cfg.stateType == "OneHand")
            {
                cfg.isAttack = true;
            }
            if (stateJson.contains("isBlock")) cfg.isBlock = stateJson["isBlock"].get<bool>();
            if (cfg.stateName == "Block" || cfg.stateType == "Block")
            {
                cfg.isBlock = true;
                cfg.isLooping = true;
                if (!stateJson.contains("moveSpeed"))
                {
                    cfg.moveSpeed = 0.0f;
                }
            }
            if (stateJson.contains("isGuardCounter")) cfg.isGuardCounter = stateJson["isGuardCounter"].get<bool>();
            if (stateJson.contains("isDeath")) cfg.isDeath = stateJson["isDeath"].get<bool>();
            if (cfg.stateName == "GuardCounter" || cfg.stateType == "GuardCounter")
            {
                cfg.isGuardCounter = true;
                cfg.isAttack = true;
            }
            if (stateJson.contains("lockMovementDirection")) cfg.lockMovementDirection = stateJson["lockMovementDirection"].get<bool>();
            if (stateJson.contains("rotateToDodgeDirection")) cfg.rotateToDodgeDirection = stateJson["rotateToDodgeDirection"].get<bool>();
            if (stateJson.contains("snapYawOnDodgeEnter")) cfg.snapYawOnDodgeEnter = stateJson["snapYawOnDodgeEnter"].get<bool>();
            if (stateJson.contains("backstepUseHop")) cfg.backstepUseHop = stateJson["backstepUseHop"].get<bool>();
            if (stateJson.contains("backstepHopHeight")) cfg.backstepHopHeight = stateJson["backstepHopHeight"].get<float>();
            if (stateJson.contains("backstepSpeedMultiplier")) cfg.backstepSpeedMultiplier = stateJson["backstepSpeedMultiplier"].get<float>();
            if (stateJson.contains("backstepDuration")) cfg.backstepDuration = stateJson["backstepDuration"].get<float>();
            if (stateJson.contains("lockOnBackBehavior")) cfg.lockOnBackBehavior = static_cast<LockOnBackDodgeBehavior>(stateJson["lockOnBackBehavior"].get<int>());
            if (stateJson.contains("backstepAnimationName") && stateJson["backstepAnimationName"].is_string()) cfg.backstepAnimationName = stateJson["backstepAnimationName"].get<std::string>();
            if (stateJson.contains("dodgeFwdAnimationName") && stateJson["dodgeFwdAnimationName"].is_string()) cfg.dodgeFwdAnimationName = stateJson["dodgeFwdAnimationName"].get<std::string>();
            if (stateJson.contains("dodgeBwdAnimationName") && stateJson["dodgeBwdAnimationName"].is_string()) cfg.dodgeBwdAnimationName = stateJson["dodgeBwdAnimationName"].get<std::string>();
            if (stateJson.contains("dodgeLeftAnimationName") && stateJson["dodgeLeftAnimationName"].is_string()) cfg.dodgeLeftAnimationName = stateJson["dodgeLeftAnimationName"].get<std::string>();
            if (stateJson.contains("dodgeRightAnimationName") && stateJson["dodgeRightAnimationName"].is_string()) cfg.dodgeRightAnimationName = stateJson["dodgeRightAnimationName"].get<std::string>();
            if (stateJson.contains("invincibilityStart")) cfg.invincibilityStart = stateJson["invincibilityStart"].get<float>();
            if (stateJson.contains("invincibilityEnd")) cfg.invincibilityEnd = stateJson["invincibilityEnd"].get<float>();
            if (cfg.stateName == "Dodge" || cfg.stateType == "Dodge")
            {
                cfg.lockMovementDirection = true;
                if (!stateJson.contains("invincibilityEnd") || cfg.invincibilityEnd <= 0.0f)
                {
                    cfg.invincibilityStart = 0.0f;
                    cfg.invincibilityEnd = (cfg.stateDuration > 0.0f) ? (cfg.stateDuration * 0.7f) : 0.6f;
                }
            }

            // Animation Anticipation Wind-Up & Hitstop Config
            if (stateJson.contains("windupPauseStart")) cfg.windupPauseStart = stateJson["windupPauseStart"].get<float>();
            if (stateJson.contains("windupPauseDuration")) cfg.windupPauseDuration = stateJson["windupPauseDuration"].get<float>();
            if (stateJson.contains("windupTimeScale")) cfg.windupTimeScale = stateJson["windupTimeScale"].get<float>();
            if (stateJson.contains("strikeSpeedMultiplier")) cfg.strikeSpeedMultiplier = stateJson["strikeSpeedMultiplier"].get<float>();
            if (stateJson.contains("hitstopFrames")) cfg.hitstopFrames = stateJson["hitstopFrames"].get<int>();
            if (stateJson.contains("hitboxStart")) cfg.hitboxStart = stateJson["hitboxStart"].get<float>();
            if (stateJson.contains("hitboxEnd")) cfg.hitboxEnd = stateJson["hitboxEnd"].get<float>();
            if (stateJson.contains("combatStateType"))
            {
                cfg.stateTypeEnum = StringToCombatStateType(stateJson["combatStateType"].get<std::string>());
            }
            else if (cfg.stateType == "Block" || cfg.stateName == "Block")
            {
                cfg.stateTypeEnum = CombatStateType::Block;
            }
            else if (cfg.stateType == "Dodge" || cfg.stateName == "Dodge")
            {
                cfg.stateTypeEnum = CombatStateType::Dodge;
            }
            else if (cfg.stateType == "Stun" || cfg.stateName == "Stun")
            {
                cfg.stateTypeEnum = CombatStateType::Stun;
            }
            else if (cfg.stateName.find("Jump") != std::string::npos)
            {
                cfg.stateTypeEnum = CombatStateType::Jump;
            }
            else if (cfg.stateType == "Fall" || cfg.stateName == "Fall")
            {
                cfg.stateTypeEnum = CombatStateType::Fall;
            }
            else if (cfg.stateType == "Land" || cfg.stateName == "Land")
            {
                cfg.stateTypeEnum = CombatStateType::Land;
            }
            else if (cfg.stateType == "Death" || cfg.stateName == "Death" || cfg.isDeath)
            {
                cfg.stateTypeEnum = CombatStateType::Death;
            }
            else if (cfg.isGuardCounter || cfg.stateName == "GuardCounter")
            {
                cfg.stateTypeEnum = CombatStateType::GuardCounter;
            }
            else if (cfg.isAttack)
            {
                cfg.stateTypeEnum = (cfg.stateName.find("3") != std::string::npos)
                    ? CombatStateType::ComboFinisher
                    : CombatStateType::Attack;
            }

            if (stateJson.contains("staminaCost")) cfg.staminaCost = stateJson["staminaCost"].get<float>();
            if (stateJson.contains("manaCost")) cfg.manaCost = stateJson["manaCost"].get<float>();
            if (stateJson.contains("staminaRegenDelay")) cfg.staminaRegenDelay = stateJson["staminaRegenDelay"].get<float>();
            if (stateJson.contains("staminaDamage")) cfg.staminaDamage = stateJson["staminaDamage"].get<float>();
            if (stateJson.contains("activeWeaponSlot") && stateJson["activeWeaponSlot"].is_string()) cfg.activeWeaponSlot = stateJson["activeWeaponSlot"].get<std::string>();
            if (stateJson.contains("comboPermutationStep")) cfg.comboPermutationStep = stateJson["comboPermutationStep"].get<int>();
            if (stateJson.contains("jumpHeight")) cfg.jumpHeight = stateJson["jumpHeight"].get<float>();
            if (stateJson.contains("keepStanceInAction")) cfg.keepStanceInAction = stateJson["keepStanceInAction"].get<bool>();
            if (stateJson.contains("useDirectionalVariants")) cfg.useDirectionalVariants = stateJson["useDirectionalVariants"].get<bool>();
            if (stateJson.contains("animStartTime")) cfg.animStartTime = stateJson["animStartTime"].get<float>();
            if (stateJson.contains("forceStunOnHit")) cfg.forceStunOnHit = stateJson["forceStunOnHit"].get<bool>();
            if (stateJson.contains("enterImpulse") && stateJson["enterImpulse"].is_array() && stateJson["enterImpulse"].size() == 3)
            {
                cfg.enterImpulse.x = stateJson["enterImpulse"][0].get<float>();
                cfg.enterImpulse.y = stateJson["enterImpulse"][1].get<float>();
                cfg.enterImpulse.z = stateJson["enterImpulse"][2].get<float>();
            }
            cfg.colliderModifiers.clear();
            if (stateJson.contains("colliderModifiers") && stateJson["colliderModifiers"].is_array())
            {
                for (const auto& modJson : stateJson["colliderModifiers"])
                {
                    StateColliderModifier mod;
                    mod.colliderTag = modJson.value("colliderTag", "");
                    mod.startTime = modJson.value("startTime", 0.0f);
                    mod.endTime = modJson.value("endTime", 999.0f);
                    mod.enableCollider = modJson.value("enableCollider", true);
                    mod.followRootMotionY = modJson.value("followRootMotionY", false);
                    mod.heightScale = modJson.value("heightScale", 1.0f);
                    mod.radiusScale = modJson.value("radiusScale", 1.0f);
                    if (modJson.contains("offsetDelta") && modJson["offsetDelta"].is_array() && modJson["offsetDelta"].size() == 3)
                    {
                        mod.offsetDelta.x = modJson["offsetDelta"][0].get<float>();
                        mod.offsetDelta.y = modJson["offsetDelta"][1].get<float>();
                        mod.offsetDelta.z = modJson["offsetDelta"][2].get<float>();
                    }
                    cfg.colliderModifiers.push_back(mod);
                }
            }

            // Deserialize modular state effects
            cfg.effects.clear();
            if (stateJson.contains("effects") && stateJson["effects"].is_array())
            {
                for (const auto& effJson : stateJson["effects"])
                {
                    StateEffectConfig eff;
                    std::string tStr = effJson.value("type", "Shockwave");
                    eff.type = StringToStateEffectType(tStr);
                    eff.triggerTime = effJson.value("triggerTime", 0.0f);

                    if (eff.type == StateEffectType::Shockwave)
                    {
                        eff.radius = effJson.value("radius", 24.0f);
                        eff.duration = effJson.value("duration", 1.1f);
                        eff.damage = effJson.value("damage", 45.0f);
                        eff.knockbackForce = effJson.value("knockbackForce", 35.0f);
                        eff.forwardOffset = effJson.value("forwardOffset", 18.0f);
                        eff.isGroundOnly = effJson.value("isGroundOnly", true);
                    }
                    else if (eff.type == StateEffectType::CameraShake)
                    {
                        eff.shakeIntensity = effJson.value("shakeIntensity", 0.5f);
                        eff.shakeDuration = effJson.value("shakeDuration", 0.3f);
                    }
                    else if (eff.type == StateEffectType::VFX)
                    {
                        eff.assetKey = effJson.value("assetKey", eff.assetKey);
                        eff.vfxAssetPath = effJson.value("vfxAssetPath", eff.vfxAssetPath);
                        eff.vfxOverrideColor = effJson.value("vfxOverrideColor", eff.vfxOverrideColor);
                        if (effJson.contains("vfxColorTint") && effJson["vfxColorTint"].is_array() && effJson["vfxColorTint"].size() == 4)
                        {
                            eff.vfxColorTint = DirectX::SimpleMath::Vector4(
                                effJson["vfxColorTint"][0].get<float>(),
                                effJson["vfxColorTint"][1].get<float>(),
                                effJson["vfxColorTint"][2].get<float>(),
                                effJson["vfxColorTint"][3].get<float>()
                            );
                        }
                        eff.vfxFollowOwner = effJson.value("vfxFollowOwner", eff.vfxFollowOwner);
                        eff.vfxUseOwnerForward = effJson.value("vfxUseOwnerForward", eff.vfxUseOwnerForward);
                        eff.vfxRepeatInterval = effJson.value("vfxRepeatInterval", eff.vfxRepeatInterval);
                        eff.vfxIntensity = effJson.value("vfxIntensity", eff.vfxIntensity);
                        if (effJson.contains("vfxLocalOffset") && effJson["vfxLocalOffset"].is_array() && effJson["vfxLocalOffset"].size() == 3)
                        {
                            eff.vfxLocalOffset.x = effJson["vfxLocalOffset"][0].get<float>();
                            eff.vfxLocalOffset.y = effJson["vfxLocalOffset"][1].get<float>();
                            eff.vfxLocalOffset.z = effJson["vfxLocalOffset"][2].get<float>();
                        }
                        if (effJson.contains("vfxLocalRotationDeg") && effJson["vfxLocalRotationDeg"].is_array() && effJson["vfxLocalRotationDeg"].size() == 3)
                        {
                            eff.vfxLocalRotationDeg.x = effJson["vfxLocalRotationDeg"][0].get<float>();
                            eff.vfxLocalRotationDeg.y = effJson["vfxLocalRotationDeg"][1].get<float>();
                            eff.vfxLocalRotationDeg.z = effJson["vfxLocalRotationDeg"][2].get<float>();
                        }
                    }
                    else if (eff.type == StateEffectType::Projectile)
                    {
                        eff.projectileSpeed = effJson.value("projectileSpeed", 120.0f);
                        eff.projectileRadius = effJson.value("projectileRadius", 2.0f);
                        eff.projectileDamage = effJson.value("projectileDamage", 18.0f);
                        eff.projectileKnockback = effJson.value("projectileKnockback", 12.0f);
                        eff.projectileLifetime = effJson.value("projectileLifetime", 3.0f);
                        eff.projectileGravityScale = effJson.value("projectileGravityScale", 0.0f);
                        eff.projectileHomingTurnRate = effJson.value("projectileHomingTurnRate", 3.5f);
                        eff.projectileExplosionRadius = effJson.value("projectileExplosionRadius", 0.0f);
                        eff.projectileCount = effJson.value("projectileCount", 1);
                        eff.projectileSpreadAngle = effJson.value("projectileSpreadAngle", 15.0f);
                        eff.projectileSocket = effJson.value("projectileSocket", "");
                        if (effJson.contains("projectileColor") && effJson["projectileColor"].is_array() && effJson["projectileColor"].size() == 4)
                        {
                            eff.projectileColor = DirectX::SimpleMath::Vector4(
                                effJson["projectileColor"][0].get<float>(),
                                effJson["projectileColor"][1].get<float>(),
                                effJson["projectileColor"][2].get<float>(),
                                effJson["projectileColor"][3].get<float>()
                            );
                        }
                        eff.assetKey = effJson.value("assetKey", "");
                        eff.projectileModelPath = effJson.value("projectileModelPath", eff.projectileModelPath);
                        eff.projectileModelScale = effJson.value("projectileModelScale", eff.projectileModelScale);
                        if (effJson.contains("projectileSpinAxisSpeedDeg") && effJson["projectileSpinAxisSpeedDeg"].is_array() && effJson["projectileSpinAxisSpeedDeg"].size() == 3)
                        {
                            eff.projectileSpinAxisSpeedDeg.x = effJson["projectileSpinAxisSpeedDeg"][0].get<float>();
                            eff.projectileSpinAxisSpeedDeg.y = effJson["projectileSpinAxisSpeedDeg"][1].get<float>();
                            eff.projectileSpinAxisSpeedDeg.z = effJson["projectileSpinAxisSpeedDeg"][2].get<float>();
                        }
                        eff.projectileHeadVFXCue = effJson.value("projectileHeadVFXCue", eff.projectileHeadVFXCue);
                        eff.projectileVFXAssetPath = effJson.value("projectileVFXAssetPath", eff.projectileVFXAssetPath);
                        eff.projectileOverrideVFXColor = effJson.value("projectileOverrideVFXColor", eff.projectileOverrideVFXColor);
                        eff.projectileFlightVFXCue = effJson.value("projectileFlightVFXCue", eff.projectileFlightVFXCue);
                        eff.projectileFlightVFXInterval = effJson.value("projectileFlightVFXInterval", eff.projectileFlightVFXInterval);
                        eff.projectileImpactVFXCue = effJson.value("projectileImpactVFXCue", eff.projectileImpactVFXCue);
                        eff.projectilePortalVFXCue = effJson.value("projectilePortalVFXCue", eff.projectilePortalVFXCue);
                        eff.projectileExplodeOnGround = effJson.value("projectileExplodeOnGround", eff.projectileExplodeOnGround);
                        eff.projectileSkyBarrage = effJson.value("projectileSkyBarrage", eff.projectileSkyBarrage);
                        eff.projectileBarrageDelayStep = effJson.value("projectileBarrageDelayStep", eff.projectileBarrageDelayStep);
                        eff.projectileBarrageHeight = effJson.value("projectileBarrageHeight", eff.projectileBarrageHeight);
                        eff.projectileBarrageScatterRadius = effJson.value("projectileBarrageScatterRadius", eff.projectileBarrageScatterRadius);
                        eff.projectileBarrageForwardDist = effJson.value("projectileBarrageForwardDist", eff.projectileBarrageForwardDist);
                        eff.projectileBarrageAngleDeg = effJson.value("projectileBarrageAngleDeg", eff.projectileBarrageAngleDeg);
                    }
                    else
                    {
                        eff.assetKey = effJson.value("assetKey", "");
                    }
                    cfg.effects.push_back(eff);
                }
            }
            else if (stateJson.value("emitShockwave", false))
            {
                StateEffectConfig legacyWave;
                legacyWave.type = StateEffectType::Shockwave;
                legacyWave.triggerTime = (cfg.hitboxStart > 0.0f) ? cfg.hitboxStart : 1.45f;
                legacyWave.radius = stateJson.value("shockwaveRadius", 24.0f);
                legacyWave.duration = stateJson.value("shockwaveDuration", 1.1f);
                legacyWave.damage = stateJson.value("shockwaveDamage", 45.0f);
                legacyWave.knockbackForce = stateJson.value("shockwaveKnockback", 35.0f);
                legacyWave.forwardOffset = stateJson.value("shockwaveForwardOffset", 18.0f);
                legacyWave.isGroundOnly = stateJson.value("shockwaveIsGroundOnly", true);
                cfg.effects.push_back(legacyWave);
            }

            // Provide responsive Souls-like defaults for existing attack states if not yet configured in JSON
            if (cfg.isAttack && !stateJson.contains("windupPauseDuration"))
            {
                bool isFinisherOrHeavy = (cfg.stateName.find("3") != std::string::npos ||
                                          cfg.stateName.find("Heavy") != std::string::npos ||
                                          cfg.stateName.find("Slam") != std::string::npos);
                if (isFinisherOrHeavy)
                {
                    cfg.windupPauseStart = 0.42f;
                    cfg.windupPauseDuration = 0.12f; // ~7 frames wind-up freeze at peak
                    cfg.windupTimeScale = 0.0f;
                    cfg.strikeSpeedMultiplier = 1.22f;
                    cfg.hitstopFrames = 8;           // Heavy impact freeze (8 frames @ 60fps)
                    if (!stateJson.contains("hitboxStart")) cfg.hitboxStart = 0.46f;
                    if (!stateJson.contains("hitboxEnd")) cfg.hitboxEnd = 0.82f;
                }
                else
                {
                    cfg.windupPauseStart = 0.42f;
                    cfg.windupPauseDuration = 0.08f; // ~5 frames wind-up freeze at peak
                    cfg.windupTimeScale = 0.0f;
                    cfg.strikeSpeedMultiplier = 1.15f;
                    cfg.hitstopFrames = 5;           // Standard impact freeze (5 frames @ 60fps)
                    if (!stateJson.contains("hitboxStart")) cfg.hitboxStart = 0.48f;
                    if (!stateJson.contains("hitboxEnd")) cfg.hitboxEnd = 0.85f;
                }
            }

            if (stateJson.contains("transitions") && stateJson["transitions"].is_object())
            {
                for (auto it = stateJson["transitions"].begin(); it != stateJson["transitions"].end(); ++it)
                {
                    TransitionData tData;
                    if (it.value().contains("targetState")) tData.targetState = it.value()["targetState"].get<std::string>();
                    if (it.value().contains("blendDuration")) tData.blendDuration = it.value()["blendDuration"].get<float>();
                    if (it.value().contains("triggerEvent")) tData.triggerEvent = it.value()["triggerEvent"].get<std::string>();
                    else tData.triggerEvent = it.key();
                    if (it.value().contains("hasExitTime")) tData.hasExitTime = it.value()["hasExitTime"].get<bool>();
                    if (it.value().contains("windowStart")) tData.windowStart = it.value()["windowStart"].get<float>();
                    if (it.value().contains("windowEnd")) tData.windowEnd = it.value()["windowEnd"].get<float>();
                    if (it.value().contains("canInterrupt")) tData.canInterrupt = it.value()["canInterrupt"].get<bool>();
                    if (it.value().contains("requireHit")) tData.requireHit = it.value()["requireHit"].get<bool>();

                    cfg.transitions[it.key()] = tData;
                }
            }

            if (stateJson.contains("comboAnimationNames") && stateJson["comboAnimationNames"].is_array())
            {
                cfg.comboAnimationNames = stateJson["comboAnimationNames"].get<std::vector<std::string>>();
            }

            if (stateJson.contains("comboEndTimes") && stateJson["comboEndTimes"].is_array())
            {
                cfg.comboEndTimes = stateJson["comboEndTimes"].get<std::vector<float>>();
            }

            if (stateJson.contains("comboWindowStarts") && stateJson["comboWindowStarts"].is_array())
            {
                cfg.comboWindowStarts = stateJson["comboWindowStarts"].get<std::vector<float>>();
            }

            if (stateJson.contains("comboBlendDurations") && stateJson["comboBlendDurations"].is_array())
            {
                cfg.comboBlendDurations = stateJson["comboBlendDurations"].get<std::vector<float>>();
            }

            if (stateJson.contains("comboExitBlendDuration") && stateJson["comboExitBlendDuration"].is_number())
            {
                cfg.comboExitBlendDuration = stateJson["comboExitBlendDuration"].get<float>();
            }

            m_stateConfigs[cfg.stateName] = cfg;
        }
    }
    RebuildAllStates();
}

#if HEIN_WITH_EDITOR
void HEIN::CombatStateMachineComponent::RebuildNodeGraphTopology()
{
    m_cachedGraphDesc.nodes.clear();
    m_cachedGraphDesc.links.clear();
    m_cachedNodeIdToName.clear();
    m_cachedGraphNodes.clear();
    m_cachedGraphLinks.clear();

    m_cachedGraphDesc.graphTitle = "Combat State Machine - Node View";
    m_cachedGraphDesc.onRenderToolbarExtra = [this]()
    {
        if (ImGui::Button("Open State Editor Window"))
        {
            m_showStateDetailsEditor = true;
        }
    };

    int nodeId = 1;
    int pinId = 1000;
    int linkId = 5000;

    std::unordered_map<std::string, int> stateToInputPin;
    std::unordered_map<std::string, int> transitionToOutputPin;
    m_cachedGraphDesc.nodes.reserve(m_stateConfigs.size());
    m_cachedGraphNodes.reserve(m_stateConfigs.size());

    // Build cached Generic Nodes
    for (const auto& [name, cfg] : m_stateConfigs)
    {
        GenericGraphNode node;
        node.id = nodeId;
        node.title = name;

        char subBuf[128];
        sprintf_s(subBuf, "Anim: %s | Dur: %.2fs | Spd: %.1f", cfg.animationName.c_str(), cfg.stateDuration, cfg.moveSpeed);
        node.subtitle = subBuf;

        // Master Input Pin
        node.inputPins.push_back({ pinId, "Enter", true });
        stateToInputPin[name] = pinId++;

        // Output Pins (Transitions)
        node.outputPins.reserve(cfg.transitions.size());
        for (const auto& [eventTag, transition] : cfg.transitions)
        {
            node.outputPins.push_back({ pinId, eventTag + " -> " + transition.targetState, false });
            transitionToOutputPin[name + "\n" + eventTag] = pinId++;
        }

        m_cachedNodeIdToName[nodeId] = name;
        m_cachedGraphNodes.push_back({ name, m_cachedGraphDesc.nodes.size() });
        m_cachedGraphDesc.nodes.push_back(std::move(node));
        nodeId++;
    }

    // Build cached Generic Links
    for (const auto& [name, cfg] : m_stateConfigs)
    {
        for (const auto& [eventTag, transition] : cfg.transitions)
        {
            auto targetIt = stateToInputPin.find(transition.targetState);
            if (targetIt != stateToInputPin.end())
            {
                GenericGraphLink link;
                link.id = linkId++;
                link.startPinId = transitionToOutputPin[name + "\n" + eventTag];
                link.endPinId = targetIt->second;

                m_cachedGraphLinks.push_back({ name, transition.targetState, m_cachedGraphDesc.links.size() });
                m_cachedGraphDesc.links.push_back(std::move(link));
            }
        }
    }
}

void HEIN::CombatStateMachineComponent::UpdateNodeGraphRuntimeState()
{
    m_cachedGraphDesc.activeNodeName = m_currentStateName;

    float currentProgress = 0.0f;
    if (m_currentState)
    {
        if (auto* universalState = dynamic_cast<UniversalCombatState*>(m_currentState))
        {
            const float duration = universalState->GetDuration();
            const float timer = universalState->GetTimer();
            currentProgress = (duration > 0.0f) ? (timer / duration) : 0.0f;
        }
    }

    for (const CachedFSMNodeEntry& entry : m_cachedGraphNodes)
    {
        GenericGraphNode& node = m_cachedGraphDesc.nodes[entry.graphNodeIndex];
        node.isActive = (entry.stateName == m_currentStateName);
        node.progress = node.isActive ? currentProgress : 0.0f;
    }

    for (const CachedFSMLinkEntry& entry : m_cachedGraphLinks)
    {
        GenericGraphLink& link = m_cachedGraphDesc.links[entry.graphLinkIndex];
        link.isPulsing = (m_transitionPulseTimer > 0.0f &&
            entry.fromState == m_lastTransitionFrom &&
            entry.targetState == m_lastTransitionTo);
        link.pulseTimer = m_transitionPulseTimer;
    }
}

void HEIN::CombatStateMachineComponent::RenderNodeGraph()
{
    if (m_nodeGraphDirty)
    {
        RebuildNodeGraphTopology();
        m_nodeGraphDirty = false;
    }

    UpdateNodeGraphRuntimeState();

    int selectedNodeId = 0;
    m_nodeGraphView.Render(m_cachedGraphDesc, &m_showNodeEditor, &selectedNodeId);

    if (selectedNodeId > 0)
    {
        auto it = m_cachedNodeIdToName.find(selectedNodeId);
        if (it != m_cachedNodeIdToName.end())
        {
            m_selectedNodeName = it->second;
        }
    }
}

static bool RenderStateResourceAndSlotControls(StateConfig& cfg)
{
    bool changed = false;
    if (ImGui::DragFloat("Stamina Cost", &cfg.staminaCost, 0.5f, 0.0f, 200.0f, "%.1f (0 = Free)")) changed = true;
    if (ImGui::DragFloat("Mana Cost", &cfg.manaCost, 0.5f, 0.0f, 200.0f, "%.1f (0 = Free)")) changed = true;
    if (ImGui::DragFloat("Stamina Regen Delay (-1 = Base Default)", &cfg.staminaRegenDelay, 0.05f, -1.0f, 5.0f, "%.2f s")) changed = true;

    char slotBuf[64] = { 0 };
    strncpy_s(slotBuf, cfg.activeWeaponSlot.c_str(), sizeof(slotBuf) - 1);
    if (ImGui::InputText("Active Weapon Slot (Empty = All)", slotBuf, sizeof(slotBuf)))
    {
        cfg.activeWeaponSlot = slotBuf;
        changed = true;
    }
    return changed;
}

static bool RenderStateOverlayControls(StateConfig& cfg)
{
    bool changed = false;
    char secAnimBuf[128] = { 0 };
    strncpy_s(secAnimBuf, cfg.secondaryAnimationName.c_str(), sizeof(secAnimBuf) - 1);
    if (ImGui::InputText("Secondary Animation", secAnimBuf, sizeof(secAnimBuf)))
    {
        cfg.secondaryAnimationName = secAnimBuf;
        changed = true;
    }
    if (ImGui::Checkbox("Use Locomotion Base", &cfg.useLocomotionBase)) changed = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("Overlay Loops", &cfg.overlayLoops)) changed = true;

    HumanoidBone splitBone = HumanoidBone::Spine;
    SkeletonProfile::TryParseBoneName(cfg.overlaySplitBone, splitBone);
    size_t boneCount = 0;
    const auto* boneTable = SkeletonProfile::GetBoneTable(boneCount);
    const char* currentLabel = SkeletonProfile::BoneToString(splitBone);
    if (ImGui::BeginCombo("Overlay Split Bone", currentLabel))
    {
        for (size_t i = 0; i < boneCount; ++i)
        {
            const bool isSelected = (boneTable[i].bone == splitBone);
            if (ImGui::Selectable(boneTable[i].name, isSelected))
            {
                cfg.overlaySplitBone = boneTable[i].name;
                changed = true;
            }
            if (isSelected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

static bool RenderCommonStateProperties(StateConfig& cfg)
{
    bool configChanged = false;

    char animBuf[128];
    strcpy_s(animBuf, cfg.animationName.c_str());
    if (ImGui::InputText("Primary Animation", animBuf, sizeof(animBuf)))
    {
        cfg.animationName = animBuf;
        configChanged = true;
    }

    if (RenderStateOverlayControls(cfg)) configChanged = true;

    if (ImGui::DragFloat("Move Speed", &cfg.moveSpeed, 0.5f, 0.0f, 100.0f)) configChanged = true;
    if (ImGui::DragFloat("State Duration", &cfg.stateDuration, 0.05f, 0.0f, 10.0f)) configChanged = true;
    if (ImGui::DragFloat("Turn Speed", &cfg.turnSpeed, 0.5f, 0.0f, 50.0f)) configChanged = true;
    if (cfg.IsJumpState() || cfg.jumpHeight > 0.001f)
    {
        if (ImGui::DragFloat("Jump Height", &cfg.jumpHeight, 0.25f, 0.0f, 100.0f, "%.2f units (0 = Enter Impulse)")) configChanged = true;
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Target apex height in world units using v_y = sqrt(2 * g * height), independent of actor mass.");
        }
    }
    if (ImGui::DragFloat3("Enter Impulse", &cfg.enterImpulse.x, 1.0f, -1000.0f, 1000.0f)) configChanged = true;

    if (ImGui::Checkbox("Is Looping", &cfg.isLooping)) configChanged = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("Is Attack", &cfg.isAttack)) configChanged = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("Is Block", &cfg.isBlock)) configChanged = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("Is Guard Counter", &cfg.isGuardCounter)) configChanged = true;
    if (ImGui::Checkbox("Lock Direction", &cfg.lockMovementDirection)) configChanged = true;

    if (cfg.IsDodgeState())
    {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.45f, 0.90f, 1.0f, 1.0f), "(Directional Dodge & Elden-Ring Backstep)");
        const char* backModes[] = { "Back-Jump / Backstep (Stay Facing)", "Directional Roll (Turn 180)" };
        int backModeIdx = static_cast<int>(cfg.lockOnBackBehavior);
        if (ImGui::Combo("Lock-On Back Input", &backModeIdx, backModes, IM_ARRAYSIZE(backModes)))
        {
            cfg.lockOnBackBehavior = static_cast<LockOnBackDodgeBehavior>(backModeIdx);
            configChanged = true;
        }
        if (ImGui::Checkbox("Rotate Into Roll Direction", &cfg.rotateToDodgeDirection)) configChanged = true;
        ImGui::SameLine();
        if (ImGui::Checkbox("Snap Yaw On Enter", &cfg.snapYawOnDodgeEnter)) configChanged = true;
        if (ImGui::Checkbox("Backstep Vertical Hop", &cfg.backstepUseHop)) configChanged = true;
        if (cfg.backstepUseHop)
        {
            if (ImGui::DragFloat("Backstep Hop Height", &cfg.backstepHopHeight, 0.1f, 0.0f, 20.0f)) configChanged = true;
        }
        if (ImGui::DragFloat("Backstep Speed Mult", &cfg.backstepSpeedMultiplier, 0.05f, 0.5f, 3.0f)) configChanged = true;
        if (ImGui::DragFloat("Backstep Duration", &cfg.backstepDuration, 0.02f, 0.15f, 2.0f)) configChanged = true;

        char backAnimBuf[64] = {};
        strncpy_s(backAnimBuf, cfg.backstepAnimationName.c_str(), sizeof(backAnimBuf) - 1);
        if (ImGui::InputText("Backstep Clip (or Fallback)", backAnimBuf, sizeof(backAnimBuf)))
        {
            cfg.backstepAnimationName = backAnimBuf;
            configChanged = true;
        }
    }

    if (ImGui::DragFloatRange2("Invincibility Window", &cfg.invincibilityStart, &cfg.invincibilityEnd, 0.05f, 0.0f, 10.0f, "Start: %.2f", "End: %.2f"))
    {
        configChanged = true;
    }

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.3f, 0.8f, 1.0f, 1.0f), "=== Combat State Role, Cost & Effects ===");
    const char* stateRoleItems[] = { "Normal", "Attack", "ComboFinisher", "Block", "Dodge", "Stun", "Jump", "GuardCounter", "Death", "Fall", "Land" };
    int currentRoleIdx = static_cast<int>(cfg.stateTypeEnum);
    if (ImGui::Combo("Combat State Role", &currentRoleIdx, stateRoleItems, IM_ARRAYSIZE(stateRoleItems)))
    {
        cfg.stateTypeEnum = static_cast<CombatStateType>(currentRoleIdx);
        cfg.isAttack = cfg.IsAttackState();
        cfg.isBlock = cfg.IsBlockState();
        cfg.isGuardCounter = (cfg.stateTypeEnum == CombatStateType::GuardCounter);
        cfg.isDeath = cfg.IsDeathState();
        configChanged = true;
    }
    if (ImGui::Checkbox("Keep Stance In Action", &cfg.keepStanceInAction)) configChanged = true;
    if (ImGui::Checkbox("Use Directional Variants (_Fwd/_Bwd/_Left/_Right)", &cfg.useDirectionalVariants)) configChanged = true;
    if (ImGui::DragFloat("Anim Start Time (s)", &cfg.animStartTime, 0.01f, 0.0f, 5.0f, "%.2f")) configChanged = true;
    if (RenderStateResourceAndSlotControls(cfg)) configChanged = true;

    if (cfg.isAttack)
    {
        if (ImGui::Checkbox("Force Stun On Hit", &cfg.forceStunOnHit)) configChanged = true;
        if (ImGui::DragFloat("Stamina Damage (On Shield)", &cfg.staminaDamage, 1.0f, 0.0f, 200.0f, "%.0f")) configChanged = true;
        if (ImGui::SliderInt("Combo Step (-1=Auto, 0=Opener, 1=Mid, 2=Finisher)", &cfg.comboPermutationStep, -1, 2)) configChanged = true;

        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.2f, 1.0f), "(Wind-Up & Hitstop)");
        if (ImGui::DragFloat("Wind-Up Pause Start (s)", &cfg.windupPauseStart, 0.01f, 0.0f, 5.0f, "%.2f")) configChanged = true;
        if (ImGui::DragFloat("Wind-Up Hold Duration (s)", &cfg.windupPauseDuration, 0.01f, 0.0f, 2.0f, "%.2f")) configChanged = true;
        if (ImGui::SliderFloat("Wind-Up TimeScale (0=Freeze)", &cfg.windupTimeScale, 0.0f, 1.0f, "%.2f")) configChanged = true;
        if (ImGui::SliderFloat("Strike Release Speed", &cfg.strikeSpeedMultiplier, 0.5f, 2.5f, "%.2fx")) configChanged = true;
        if (ImGui::SliderInt("Hitstop Frames (60fps)", &cfg.hitstopFrames, 0, 20)) configChanged = true;
        if (ImGui::DragFloatRange2("Active Hitbox Window", &cfg.hitboxStart, &cfg.hitboxEnd, 0.02f, 0.0f, 5.0f, "Start: %.2f", "End: %.2f"))
        {
            configChanged = true;
        }
    }

    return configChanged;
}

void HEIN::CombatStateMachineComponent::RenderStateDetailsWindow()
{
    ImGui::SetNextWindowSize(ImVec2(500, 650), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Combat State Machine - State Editor", &m_showStateDetailsEditor))
    {
        ImGui::End();
        return;
    }

    if (m_stateConfigs.empty())
    {
        ImGui::TextDisabled("No states configured in this state machine.");
        ImGui::End();
        return;
    }

    bool configChanged = false;

    if (ImGui::BeginCombo("Editing State", m_selectedNodeName.empty() ? "<Select a State>" : m_selectedNodeName.c_str()))
    {
        for (auto& [name, cfg] : m_stateConfigs)
        {
            bool isSelected = (m_selectedNodeName == name);
            if (ImGui::Selectable(name.c_str(), isSelected))
            {
                m_selectedNodeName = name;
            }
            if (isSelected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    if (!m_selectedNodeName.empty() && m_stateConfigs.contains(m_selectedNodeName))
    {
        auto& cfg = m_stateConfigs[m_selectedNodeName];
        ImGui::PushID(m_selectedNodeName.c_str());

        bool isCurrent = (m_currentStateName == m_selectedNodeName);
        if (isCurrent)
        {
            ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "[ACTIVE]");
            ImGui::SameLine();
        }

        if (ImGui::Button("Play State Live"))
        {
            ChangeState(m_selectedNodeName, 0.1f);
            ApplyPendingState();
        }

        if (RenderCommonStateProperties(cfg)) configChanged = true;

        ImGui::Separator();
        if (ImGui::TreeNode("Transitions (Arrows / Links)"))
        {
            std::string transitionToRemove = "";
            for (auto& [eventTag, transition] : cfg.transitions)
            {
                ImGui::PushID(eventTag.c_str());
                ImGui::TextColored(ImVec4(1, 0.8f, 0, 1), "[ %s ] -> %s", eventTag.c_str(), transition.targetState.c_str());
                ImGui::SameLine();
                if (ImGui::Button("Delete"))
                {
                    transitionToRemove = eventTag;
                }
                ImGui::PopID();
            }
            if (!transitionToRemove.empty())
            {
                cfg.transitions.erase(transitionToRemove);
                configChanged = true;
            }
            ImGui::TreePop();
        }

        ImGui::PopID();
    }

    if (configChanged)
    {
        RebuildAllStates();
    }

    ImGui::End();
}

void HEIN::CombatStateMachineComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
    if (ImGui::CollapsingHeader("Combat State Machine Component", ImGuiTreeNodeFlags_DefaultOpen))
    {
        // TRIGGER FOR VISUAL GRAPH
        ImGui::Checkbox("Open Visual Combat Node View", &m_showNodeEditor);
        ImGui::SameLine();
        ImGui::Checkbox("Open Combat State Editor", &m_showStateDetailsEditor);

        // RUNTIME DEBUG INFO
        ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "Active State: %s", m_currentStateName.c_str());
        if (auto* universalState = dynamic_cast<UniversalCombatState*>(m_currentState))
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(Timer: %.2fs)", universalState->GetTimer());

            if (universalState->IsInWindupPause())
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.15f, 1.0f), "[WIND-UP PAUSE]");
            }
            if (universalState->IsWeaponHitboxActive())
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "[HITBOX ACTIVE]");
            }
        }
        if (m_owner)
        {
            ImGui::Text("Actor TimeScale: %.2f | Hitstop: %s (%.3fs)",
                m_owner->GetEffectiveTimeScale(),
                m_owner->IsHitstopped() ? "FROZEN" : "Active",
                m_owner->GetHitstopTimer());

            if (auto* bb = m_owner->GetComponent<CombatBlackBoard>(); bb && bb->useStamina)
            {
                if (ImGui::TreeNodeEx("Stamina Tuning", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    float stamPct = (bb->maxStamina > 0.0f) ? (bb->currentStamina / bb->maxStamina) : 0.0f;
                    char stamBuf[64];
                    sprintf_s(stamBuf, "%.1f / %.1f (%.0f%%)", bb->currentStamina, bb->maxStamina, stamPct * 100.0f);
                    ImGui::ProgressBar(std::clamp(stamPct, 0.0f, 1.0f), ImVec2(-1.0f, 18.0f), stamBuf);

                    ImGui::DragFloat("Stamina Recovery Rate (/s)", &bb->staminaRecoveryRate, 0.5f, 0.0f, 300.0f, "%.1f pts/sec");
                    ImGui::DragFloat("Blocking Recovery Rate (/s)", &bb->blockHeldRecoveryRate, 0.5f, 0.0f, 150.0f, "%.1f pts/sec");
                    ImGui::DragFloat("Base Stamina Regen Delay (s)", &bb->baseStaminaRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
                    ImGui::DragFloat("Exhaustion Penalty Delay (s)", &bb->exhaustedRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
                    ImGui::DragFloat("Max Stamina", &bb->maxStamina, 1.0f, 10.0f, 1000.0f, "%.0f");
                    ImGui::TreePop();
                }
            }
        }
        ImGui::Separator();

        // ASSET MANAGEMENT
        char pathBuf[256] = { 0 };
        strncpy_s(pathBuf, m_configPath.c_str(), sizeof(pathBuf) - 1);
        if (ImGui::InputText("Combat Asset Path", pathBuf, sizeof(pathBuf)))
        {
            m_configPath = pathBuf;
        }
        if (!m_configPath.empty())
        {
            if (ImGui::Button("Reload from Asset"))
            {
                if (LoadFromConfigFile(m_configPath))
                {
                    RebuildAllStates();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Save to Asset"))
            {
                SaveToConfigFile(m_configPath);
            }
        }
        ImGui::Separator();

        // SELECTED STATE EDITOR (Replaces the massive loop)
        bool configChanged = false;
        std::string stateToRemove = "";

        if (ImGui::BeginCombo("Editing State", m_selectedNodeName.empty() ? "<Select a State>" : m_selectedNodeName.c_str()))
        {
            for (auto& [name, cfg] : m_stateConfigs)
            {
                bool isSelected = (m_selectedNodeName == name);
                if (ImGui::Selectable(name.c_str(), isSelected))
                {
                    m_selectedNodeName = name;
                }
                if (isSelected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        if (!m_selectedNodeName.empty() && m_stateConfigs.contains(m_selectedNodeName))
        {
            auto& cfg = m_stateConfigs[m_selectedNodeName];
            ImGui::PushID(m_selectedNodeName.c_str());

            bool isCurrent = (m_currentStateName == m_selectedNodeName);
            if (isCurrent)
            {
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "[ACTIVE]");
                ImGui::SameLine();
            }

            if (ImGui::Button("Play State"))
            {
                ChangeState(m_selectedNodeName, 0.1f);
                ApplyPendingState();
            }

            if (RenderCommonStateProperties(cfg)) configChanged = true;

            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.2f, 1.0f), "Modular State Action Effects (%zu active)", cfg.effects.size());

            if (ImGui::Button("+ Add Shockwave Effect"))
            {
                StateEffectConfig newWave;
                newWave.type = StateEffectType::Shockwave;
                newWave.triggerTime = cfg.hitboxStart;
                cfg.effects.push_back(newWave);
                configChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Add Camera Shake"))
            {
                StateEffectConfig newShake;
                newShake.type = StateEffectType::CameraShake;
                newShake.triggerTime = cfg.hitboxStart;
                cfg.effects.push_back(newShake);
                configChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Add Sound Cue"))
            {
                StateEffectConfig newSound;
                newSound.type = StateEffectType::SoundCue;
                newSound.triggerTime = (cfg.hitboxStart > 0.0f) ? cfg.hitboxStart : 0.1f;
                newSound.assetKey = "Slash1";
                if (m_owner)
                {
                    if (auto* sc = m_owner->GetComponent<SoundComponent>())
                    {
                        if (!sc->GetCues().empty())
                        {
                            newSound.assetKey = sc->GetCues().front().cueName;
                        }
                    }
                }
                cfg.effects.push_back(newSound);
                configChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Add VFX Effect"))
            {
                StateEffectConfig newVFX;
                newVFX.type = StateEffectType::VFX;
                newVFX.triggerTime = (cfg.hitboxStart > 0.0f) ? cfg.hitboxStart : 0.0f;
                newVFX.assetKey = "CastSigil";
                if (m_owner)
                {
                    if (auto* pc = m_owner->GetComponent<ParticleComponent>())
                    {
                        for (const auto& slot : pc->GetEmitters())
                        {
                            if (!slot.triggerCue.empty())
                            {
                                newVFX.assetKey = slot.triggerCue;
                                break;
                            }
                        }
                    }
                }
                cfg.effects.push_back(newVFX);
                configChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Add Projectile Effect"))
            {
                StateEffectConfig newProj;
                newProj.type = StateEffectType::Projectile;
                newProj.triggerTime = (cfg.hitboxStart > 0.0f) ? cfg.hitboxStart : 0.2f;
                cfg.effects.push_back(newProj);
                configChanged = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("+ Add Reset Swing"))
            {
                StateEffectConfig newReset;
                newReset.type = StateEffectType::ResetWeaponSwing;
                newReset.triggerTime = (cfg.hitboxStart > 0.0f) ? cfg.hitboxStart : 0.2f;
                cfg.effects.push_back(newReset);
                configChanged = true;
            }

            int effectToDelete = -1;
            for (int effIdx = 0; effIdx < static_cast<int>(cfg.effects.size()); ++effIdx)
            {
                auto& eff = cfg.effects[effIdx];
                ImGui::PushID(effIdx);
                ImGui::Separator();
                ImGui::Text("[%d] %s", effIdx + 1, StateEffectTypeToString(eff.type).c_str());
                ImGui::SameLine();
                if (ImGui::Button("Delete Effect"))
                {
                    effectToDelete = effIdx;
                }

                if (ImGui::DragFloat("Trigger Time (s)", &eff.triggerTime, 0.02f, 0.0f, 5.0f, "%.2f s")) configChanged = true;

                if (eff.type == StateEffectType::Shockwave)
                {
                    if (ImGui::DragFloat("Wave Radius", &eff.radius, 0.5f, 1.0f, 100.0f, "%.1f m")) configChanged = true;
                    if (ImGui::DragFloat("Wave Duration", &eff.duration, 0.05f, 0.1f, 5.0f, "%.2f s")) configChanged = true;
                    if (ImGui::DragFloat("Wave Damage", &eff.damage, 1.0f, 0.0f, 500.0f, "%.0f")) configChanged = true;
                    if (ImGui::DragFloat("Wave Knockback", &eff.knockbackForce, 1.0f, 0.0f, 100.0f, "%.1f")) configChanged = true;
                    if (ImGui::DragFloat("Forward Offset", &eff.forwardOffset, 0.5f, -20.0f, 50.0f, "%.1f m")) configChanged = true;
                    if (ImGui::Checkbox("Ground Only (Jump Evadable)", &eff.isGroundOnly)) configChanged = true;
                }
                else if (eff.type == StateEffectType::CameraShake)
                {
                    if (ImGui::SliderFloat("Shake Intensity", &eff.shakeIntensity, 0.0f, 2.0f, "%.2f")) configChanged = true;
                    if (ImGui::SliderFloat("Shake Duration", &eff.shakeDuration, 0.05f, 2.0f, "%.2f s")) configChanged = true;
                }
                else if (eff.type == StateEffectType::SoundCue)
                {
                    SoundComponent* soundComp = m_owner ? m_owner->GetComponent<SoundComponent>() : nullptr;
                    if (!soundComp)
                    {
                        ImGui::TextDisabled("No SoundComponent on this Actor yet.");
                        if (m_owner && ImGui::Button("+ Attach SoundComponent with Combat Preset"))
                        {
                            soundComp = m_owner->AddComponent<SoundComponent>();
                            soundComp->ApplyPreset("CombatCharacter");
                            soundComp->Start();
                        }
                    }
                    else
                    {
                        const auto& cues = soundComp->GetCues();
                        if (!cues.empty())
                        {
                            if (ImGui::BeginCombo("SoundComponent Cue", eff.assetKey.empty() ? "<Select Cue>" : eff.assetKey.c_str()))
                            {
                                for (const auto& c : cues)
                                {
                                    bool isSel = (eff.assetKey == c.cueName);
                                    if (ImGui::Selectable(c.cueName.c_str(), isSel))
                                    {
                                        eff.assetKey = c.cueName;
                                        configChanged = true;
                                    }
                                    if (isSel) ImGui::SetItemDefaultFocus();
                                }
                                ImGui::EndCombo();
                            }
                        }
                    }

                    char cueBuf[128] = { 0 };
                    strncpy_s(cueBuf, eff.assetKey.c_str(), sizeof(cueBuf) - 1);
                    if (ImGui::InputText("Sound Cue Key", cueBuf, sizeof(cueBuf)))
                    {
                        eff.assetKey = cueBuf;
                        configChanged = true;
                    }
                    if (soundComp)
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Test Play"))
                        {
                            soundComp->PlayCueOrFallbackPath(eff.assetKey, AudioBus::CombatSFX, 1.0f);
                        }
                    }
                }
                else if (eff.type == StateEffectType::VFX)
                {
                    ParticleComponent* particleComp = m_owner ? m_owner->GetComponent<ParticleComponent>() : nullptr;
                    const std::vector<std::string> availableAssets = ParticleComponent::ListAvailableVFXAssets();
                    const char* assetPreview = eff.vfxAssetPath.empty() ? "<Actor ParticleComponent>" : eff.vfxAssetPath.c_str();
                    if (ImGui::BeginCombo("VFX Asset", assetPreview))
                    {
                        const bool isActorDefault = eff.vfxAssetPath.empty();
                        if (ImGui::Selectable("<Actor ParticleComponent>", isActorDefault))
                        {
                            eff.vfxAssetPath.clear();
                            configChanged = true;
                        }
                        if (isActorDefault) ImGui::SetItemDefaultFocus();

                        for (const auto& assetPath : availableAssets)
                        {
                            const bool isSel = (eff.vfxAssetPath == assetPath);
                            if (ImGui::Selectable(assetPath.c_str(), isSel))
                            {
                                eff.vfxAssetPath = assetPath;
                                const auto assetCues = ParticleComponent::GetCueNamesInAsset(assetPath);
                                if (!assetCues.empty() &&
                                    std::find(assetCues.begin(), assetCues.end(), eff.assetKey) == assetCues.end())
                                {
                                    eff.assetKey = (assetCues.size() == 1) ? assetCues[0] : "";
                                }
                                configChanged = true;
                            }
                            if (isSel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }

                    std::vector<std::string> uniqueCues;
                    if (!eff.vfxAssetPath.empty())
                    {
                        uniqueCues = ParticleComponent::GetCueNamesInAsset(eff.vfxAssetPath);
                    }
                    else if (particleComp)
                    {
                        for (const auto& slot : particleComp->GetEmitters())
                        {
                            if (!slot.triggerCue.empty() &&
                                std::find(uniqueCues.begin(), uniqueCues.end(), slot.triggerCue) == uniqueCues.end())
                            {
                                uniqueCues.push_back(slot.triggerCue);
                            }
                        }
                    }

                    const char* cuePreview = eff.assetKey.empty()
                        ? (eff.vfxAssetPath.empty() ? "<Select Cue>" : "<All Slots in Asset>")
                        : eff.assetKey.c_str();
                    if (!uniqueCues.empty() || !eff.vfxAssetPath.empty())
                    {
                        if (ImGui::BeginCombo("Particle Cue", cuePreview))
                        {
                            if (!eff.vfxAssetPath.empty())
                            {
                                const bool allSel = eff.assetKey.empty();
                                if (ImGui::Selectable("<All Slots in Asset>", allSel))
                                {
                                    eff.assetKey.clear();
                                    configChanged = true;
                                }
                                if (allSel) ImGui::SetItemDefaultFocus();
                            }
                            for (const auto& cueName : uniqueCues)
                            {
                                bool isSel = (eff.assetKey == cueName);
                                if (ImGui::Selectable(cueName.c_str(), isSel))
                                {
                                    eff.assetKey = cueName;
                                    configChanged = true;
                                }
                                if (isSel) ImGui::SetItemDefaultFocus();
                            }
                            ImGui::EndCombo();
                        }
                    }

                    char vfxCueBuf[128] = { 0 };
                    strncpy_s(vfxCueBuf, eff.assetKey.c_str(), sizeof(vfxCueBuf) - 1);
                    if (ImGui::InputText("VFX Cue Key", vfxCueBuf, sizeof(vfxCueBuf)))
                    {
                        eff.assetKey = vfxCueBuf;
                        configChanged = true;
                    }
                    if (!particleComp)
                    {
                        ImGui::TextDisabled("No ParticleComponent on this Actor yet.");
                    }
                    else
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Test Emit"))
                        {
                            const DirectX::SimpleMath::Vector4* tintPtr = eff.vfxOverrideColor ? &eff.vfxColorTint : nullptr;
                            if (!eff.vfxAssetPath.empty())
                            {
                                if (eff.vfxFollowOwner)
                                {
                                    particleComp->EmitAssetCueFollowingActor(eff.vfxAssetPath, eff.assetKey, eff.vfxLocalOffset, eff.vfxUseOwnerForward, eff.vfxIntensity, eff.vfxLocalRotationDeg, tintPtr);
                                }
                                else
                                {
                                    DirectX::SimpleMath::Vector3 emitPos = DirectX::SimpleMath::Vector3::Zero;
                                    DirectX::SimpleMath::Vector3 emitDir = DirectX::SimpleMath::Vector3::UnitY;
                                    HEIN::ParticleComponent::ResolveActorEmitTransform(m_owner, eff.vfxLocalOffset, eff.vfxUseOwnerForward, emitPos, emitDir);
                                    particleComp->EmitAssetCue(eff.vfxAssetPath, eff.assetKey, emitPos, emitDir, eff.vfxIntensity, eff.vfxLocalRotationDeg, tintPtr);
                                }
                            }
                            else
                            {
                                if (eff.vfxFollowOwner)
                                {
                                    particleComp->EmitCueFollowingActor(eff.assetKey, eff.vfxLocalOffset, eff.vfxUseOwnerForward, eff.vfxIntensity, eff.vfxLocalRotationDeg, tintPtr);
                                }
                                else
                                {
                                    DirectX::SimpleMath::Vector3 emitPos = DirectX::SimpleMath::Vector3::Zero;
                                    DirectX::SimpleMath::Vector3 emitDir = DirectX::SimpleMath::Vector3::UnitY;
                                    HEIN::ParticleComponent::ResolveActorEmitTransform(m_owner, eff.vfxLocalOffset, eff.vfxUseOwnerForward, emitPos, emitDir);
                                    particleComp->EmitCue(eff.assetKey, emitPos, emitDir, eff.vfxIntensity, eff.vfxLocalRotationDeg, tintPtr);
                                }
                            }
                        }
                    }

                    if (ImGui::Checkbox("Override Color", &eff.vfxOverrideColor)) configChanged = true;
                    if (eff.vfxOverrideColor)
                    {
                        if (ImGui::ColorEdit4("Color Tint", &eff.vfxColorTint.x)) configChanged = true;
                    }
                    if (ImGui::Checkbox("Follow Owner Transform", &eff.vfxFollowOwner)) configChanged = true;
                    if (ImGui::Checkbox("Use Owner Forward (Plane/Shield)", &eff.vfxUseOwnerForward)) configChanged = true;
                    if (ImGui::DragFloat("Repeat Interval (0 = One-Shot)", &eff.vfxRepeatInterval, 0.02f, 0.0f, 5.0f, "%.2f s")) configChanged = true;
                    if (ImGui::DragFloat("VFX Intensity", &eff.vfxIntensity, 0.05f, 0.1f, 10.0f, "%.2f")) configChanged = true;
                    if (ImGui::DragFloat3("Local Offset", &eff.vfxLocalOffset.x, 0.1f, -20.0f, 20.0f, "%.2f")) configChanged = true;
                    if (ImGui::DragFloat3("Local Rotation (deg)", &eff.vfxLocalRotationDeg.x, 1.0f, -180.0f, 180.0f, "%.1f deg")) configChanged = true;
                }
                else if (eff.type == StateEffectType::Projectile)
                {
                    if (ImGui::DragFloat("Projectile Speed", &eff.projectileSpeed, 1.0f, 5.0f, 500.0f, "%.1f")) configChanged = true;
                    if (ImGui::DragFloat("Projectile Radius", &eff.projectileRadius, 0.1f, 0.2f, 20.0f, "%.2f")) configChanged = true;
                    if (ImGui::DragFloat("Projectile Damage", &eff.projectileDamage, 1.0f, 0.0f, 500.0f, "%.0f")) configChanged = true;
                    if (ImGui::DragFloat("Projectile Knockback", &eff.projectileKnockback, 0.5f, 0.0f, 100.0f, "%.1f")) configChanged = true;
                    if (ImGui::DragFloat("Projectile Lifetime", &eff.projectileLifetime, 0.1f, 0.1f, 15.0f, "%.2f s")) configChanged = true;
                    if (ImGui::DragFloat("Gravity Scale", &eff.projectileGravityScale, 0.05f, 0.0f, 5.0f, "%.2f")) configChanged = true;
                    if (ImGui::DragFloat("Homing Turn Rate", &eff.projectileHomingTurnRate, 0.1f, 0.0f, 20.0f, "%.2f rad/s")) configChanged = true;
                    if (ImGui::DragFloat("Explosion Radius", &eff.projectileExplosionRadius, 0.5f, 0.0f, 50.0f, "%.1f")) configChanged = true;
                    if (ImGui::SliderInt("Projectile Count", &eff.projectileCount, 1, 12)) configChanged = true;
                    if (eff.projectileCount > 1)
                    {
                        if (ImGui::DragFloat("Spread Angle (deg)", &eff.projectileSpreadAngle, 0.5f, 0.0f, 180.0f, "%.1f")) configChanged = true;
                    }
                    char projSocketBuf[64] = { 0 };
                    strncpy_s(projSocketBuf, eff.projectileSocket.c_str(), sizeof(projSocketBuf) - 1);
                    if (ImGui::InputText("Spawn Socket Override", projSocketBuf, sizeof(projSocketBuf)))
                    {
                        eff.projectileSocket = projSocketBuf;
                        configChanged = true;
                    }
                    if (ImGui::ColorEdit4("Projectile Color", &eff.projectileColor.x)) configChanged = true;

                    char projModelBuf[260] = { 0 };
                    strncpy_s(projModelBuf, eff.projectileModelPath.c_str(), sizeof(projModelBuf) - 1);
                    if (ImGui::InputText("3D Model Path (or procedural:boulder)", projModelBuf, sizeof(projModelBuf)))
                    {
                        eff.projectileModelPath = projModelBuf;
                        configChanged = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Boulder"))
                    {
                        eff.projectileModelPath = "procedural:boulder";
                        configChanged = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear##ProjModel"))
                    {
                        eff.projectileModelPath.clear();
                        configChanged = true;
                    }
                    if (ImGui::DragFloat("Model Scale", &eff.projectileModelScale, 0.05f, 0.05f, 10.0f, "%.2f")) configChanged = true;
                    if (ImGui::DragFloat3("Spin Speed (deg/s)", &eff.projectileSpinAxisSpeedDeg.x, 5.0f, -720.0f, 720.0f, "%.0f")) configChanged = true;

                    const std::vector<std::string> projVfxAssets = ParticleComponent::ListAvailableVFXAssets();
                    const char* projAssetPreview = eff.projectileVFXAssetPath.empty() ? "<Actor ParticleComponent>" : eff.projectileVFXAssetPath.c_str();
                    if (ImGui::BeginCombo("Projectile VFX Asset", projAssetPreview))
                    {
                        const bool isActorDefault = eff.projectileVFXAssetPath.empty();
                        if (ImGui::Selectable("<Actor ParticleComponent>", isActorDefault))
                        {
                            eff.projectileVFXAssetPath.clear();
                            configChanged = true;
                        }
                        if (isActorDefault) ImGui::SetItemDefaultFocus();
                        for (const auto& assetPath : projVfxAssets)
                        {
                            const bool isSel = (eff.projectileVFXAssetPath == assetPath);
                            if (ImGui::Selectable(assetPath.c_str(), isSel))
                            {
                                eff.projectileVFXAssetPath = assetPath;
                                configChanged = true;
                            }
                            if (isSel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                    if (!eff.projectileVFXAssetPath.empty())
                    {
                        const auto assetCues = ParticleComponent::GetCueNamesInAsset(eff.projectileVFXAssetPath);
                        if (!assetCues.empty())
                        {
                            std::string cueSummary = "Asset Cues: ";
                            for (size_t c = 0; c < assetCues.size(); ++c)
                            {
                                if (c > 0) cueSummary += ", ";
                                cueSummary += assetCues[c];
                            }
                            ImGui::TextDisabled("%s", cueSummary.c_str());
                        }
                    }
                    if (ImGui::Checkbox("Tint Projectile VFX by Projectile Color", &eff.projectileOverrideVFXColor)) configChanged = true;

                    char headCueBuf[128] = { 0 };
                    strncpy_s(headCueBuf, eff.projectileHeadVFXCue.c_str(), sizeof(headCueBuf) - 1);
                    if (ImGui::InputText("Head VFX Cue", headCueBuf, sizeof(headCueBuf)))
                    {
                        eff.projectileHeadVFXCue = headCueBuf;
                        configChanged = true;
                    }

                    char flightCueBuf[128] = { 0 };
                    strncpy_s(flightCueBuf, eff.projectileFlightVFXCue.c_str(), sizeof(flightCueBuf) - 1);
                    if (ImGui::InputText("Flight VFX Cue", flightCueBuf, sizeof(flightCueBuf)))
                    {
                        eff.projectileFlightVFXCue = flightCueBuf;
                        configChanged = true;
                    }
                    if (ImGui::DragFloat("Flight VFX Interval", &eff.projectileFlightVFXInterval, 0.01f, 0.01f, 1.0f, "%.2f s")) configChanged = true;

                    char impactCueBuf[128] = { 0 };
                    strncpy_s(impactCueBuf, eff.projectileImpactVFXCue.c_str(), sizeof(impactCueBuf) - 1);
                    if (ImGui::InputText("Impact VFX Cue", impactCueBuf, sizeof(impactCueBuf)))
                    {
                        eff.projectileImpactVFXCue = impactCueBuf;
                        configChanged = true;
                    }

                    char portalCueBuf[128] = { 0 };
                    strncpy_s(portalCueBuf, eff.projectilePortalVFXCue.c_str(), sizeof(portalCueBuf) - 1);
                    if (ImGui::InputText("Portal VFX Cue", portalCueBuf, sizeof(portalCueBuf)))
                    {
                        eff.projectilePortalVFXCue = portalCueBuf;
                        configChanged = true;
                    }

                    if (ImGui::Checkbox("Explode On Ground Contact", &eff.projectileExplodeOnGround)) configChanged = true;
                    if (ImGui::Checkbox("Sky Barrage (Staggered Rain)", &eff.projectileSkyBarrage)) configChanged = true;
                    if (eff.projectileSkyBarrage)
                    {
                        if (ImGui::DragFloat("Barrage Delay Step", &eff.projectileBarrageDelayStep, 0.02f, 0.0f, 1.0f, "%.2f s")) configChanged = true;
                        if (ImGui::DragFloat("Barrage Spawn Height", &eff.projectileBarrageHeight, 0.5f, 5.0f, 100.0f, "%.1f m")) configChanged = true;
                        if (ImGui::DragFloat("Barrage Forward Dist", &eff.projectileBarrageForwardDist, 0.5f, -100.0f, 100.0f, "%.1f m")) configChanged = true;
                        if (ImGui::DragFloat("Barrage Fall Angle", &eff.projectileBarrageAngleDeg, 0.5f, 5.0f, 90.0f, "%.1f deg")) configChanged = true;
                        if (ImGui::DragFloat("Barrage Scatter Radius", &eff.projectileBarrageScatterRadius, 0.5f, 0.0f, 40.0f, "%.1f m")) configChanged = true;
                    }
                }
                else if (eff.type == StateEffectType::ResetWeaponSwing)
                {
                    char slotResetBuf[64] = { 0 };
                    strncpy_s(slotResetBuf, eff.assetKey.c_str(), sizeof(slotResetBuf) - 1);
                    if (ImGui::InputText("Target Slot (Empty = Active/All)", slotResetBuf, sizeof(slotResetBuf)))
                    {
                        eff.assetKey = slotResetBuf;
                        configChanged = true;
                    }
                }
                ImGui::PopID();
            }

            if (effectToDelete >= 0 && effectToDelete < static_cast<int>(cfg.effects.size()))
            {
                cfg.effects.erase(cfg.effects.begin() + effectToDelete);
                configChanged = true;
            }
            ImGui::Separator();

            if (ImGui::TreeNode("State Collider Modifiers (Hurtbox Immunity / Root Resize)"))
            {
                std::vector<std::string> actorColliderTags;
                if (m_owner)
                {
                    m_owner->ForEachComponent<ICollisionShapeProvider>([&](ICollisionShapeProvider* provider)
                    {
                        if (provider)
                        {
                            provider->CollectColliderTags(actorColliderTags);
                        }
                    });
                }

                if (ImGui::Button("+ Add Collider Modifier"))
                {
                    StateColliderModifier newMod;
                    if (!actorColliderTags.empty()) newMod.colliderTag = actorColliderTags[0];
                    newMod.endTime = (cfg.stateDuration > 0.0f) ? cfg.stateDuration : 1.0f;
                    cfg.colliderModifiers.push_back(newMod);
                    configChanged = true;
                }

                int modToDelete = -1;
                for (int modIdx = 0; modIdx < static_cast<int>(cfg.colliderModifiers.size()); ++modIdx)
                {
                    auto& mod = cfg.colliderModifiers[modIdx];
                    ImGui::PushID(modIdx);
                    ImGui::Separator();

                    if (!actorColliderTags.empty())
                    {
                        int selectedIdx = 0;
                        for (int k = 0; k < static_cast<int>(actorColliderTags.size()); ++k)
                        {
                            if (actorColliderTags[k] == mod.colliderTag)
                            {
                                selectedIdx = k;
                                break;
                            }
                        }
                        if (ImGui::BeginCombo("Target Collider", mod.colliderTag.empty() ? "<Select>" : mod.colliderTag.c_str()))
                        {
                            for (int k = 0; k < static_cast<int>(actorColliderTags.size()); ++k)
                            {
                                bool isSelected = (selectedIdx == k);
                                if (ImGui::Selectable(actorColliderTags[k].c_str(), isSelected))
                                {
                                    mod.colliderTag = actorColliderTags[k];
                                    configChanged = true;
                                }
                                if (isSelected) ImGui::SetItemDefaultFocus();
                            }
                            ImGui::EndCombo();
                        }
                    }
                    else
                    {
                        char tagBuf[128] = { 0 };
                        strncpy_s(tagBuf, mod.colliderTag.c_str(), sizeof(tagBuf) - 1);
                        if (ImGui::InputText("Target Collider Tag", tagBuf, sizeof(tagBuf)))
                        {
                            mod.colliderTag = tagBuf;
                            configChanged = true;
                        }
                    }

                    ImGui::SameLine();
                    if (ImGui::SmallButton("Delete"))
                    {
                        modToDelete = modIdx;
                    }

                    if (ImGui::DragFloatRange2("Active Window (s)", &mod.startTime, &mod.endTime, 0.02f, 0.0f, 10.0f, "Start: %.2f", "End: %.2f")) configChanged = true;
                    if (ImGui::Checkbox("Collider Enabled (Uncheck = Immune)", &mod.enableCollider)) configChanged = true;
                    ImGui::SameLine();
                    if (ImGui::Checkbox("Follow Root Bone Y", &mod.followRootMotionY)) configChanged = true;
                    if (ImGui::DragFloat("Height Scale", &mod.heightScale, 0.02f, 0.1f, 5.0f, "%.2fx")) configChanged = true;
                    if (ImGui::DragFloat("Radius Scale", &mod.radiusScale, 0.02f, 0.1f, 5.0f, "%.2fx")) configChanged = true;
                    if (ImGui::DragFloat3("Offset Delta", &mod.offsetDelta.x, 0.5f, -200.0f, 200.0f)) configChanged = true;
                    ImGui::PopID();
                }

                if (modToDelete >= 0 && modToDelete < static_cast<int>(cfg.colliderModifiers.size()))
                {
                    cfg.colliderModifiers.erase(cfg.colliderModifiers.begin() + modToDelete);
                    configChanged = true;
                }
                ImGui::TreePop();
            }

            if (ImGui::TreeNode("Transitions (Arrows / Links)"))
            {
                if (ImGui::Button("Quick: Set ALL to Instant Cancel (Skip Anim)"))
                {
                    for (auto& [k, t] : cfg.transitions)
                    {
                        if (!t.hasExitTime) t.canInterrupt = true;
                    }
                    configChanged = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Quick: Reset to Timed Windows"))
                {
                    for (auto& [k, t] : cfg.transitions)
                    {
                        if (!t.hasExitTime) { t.canInterrupt = false; t.windowStart = 0.4f; t.windowEnd = 1.1f; }
                    }
                    configChanged = true;
                }

                std::string transitionToRemove = "";
                for (auto& [eventTag, transition] : cfg.transitions)
                {
                    ImGui::PushID(eventTag.c_str());
                    ImGui::TextColored(ImVec4(1, 0.8f, 0, 1), "[ %s ]", eventTag.c_str());

                    char targetBuf[128];
                    strcpy_s(targetBuf, transition.targetState.c_str());
                    if (ImGui::InputText("Target State", targetBuf, sizeof(targetBuf)))
                    {
                        transition.targetState = targetBuf;
                        configChanged = true;
                    }

                    char triggerBuf[128];
                    strcpy_s(triggerBuf, transition.triggerEvent.c_str());
                    if (ImGui::InputText("Trigger Event", triggerBuf, sizeof(triggerBuf)))
                    {
                        transition.triggerEvent = triggerBuf;
                        configChanged = true;
                    }

                    if (ImGui::DragFloat("Blend Duration", &transition.blendDuration, 0.01f, 0.0f, 2.0f, "%.2f s"))
                    {
                        configChanged = true;
                    }

                    if (ImGui::Checkbox("Has Exit Time", &transition.hasExitTime))
                    {
                        configChanged = true;
                    }

                    if (ImGui::Checkbox("Require Hit Confirm (Combos)", &transition.requireHit))
                    {
                        configChanged = true;
                    }

                    if (!transition.hasExitTime)
                    {
                        if (ImGui::Checkbox("Instant Cancel (Skip Animation on Press)", &transition.canInterrupt))
                        {
                            configChanged = true;
                        }

                        if (transition.canInterrupt)
                        {
                            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "  -> Mode: Instant Skip on Input");
                        }
                        else
                        {
                            if (ImGui::DragFloatRange2("Combo Window", &transition.windowStart, &transition.windowEnd, 0.05f, 0.0f, 10.0f, "Open: %.2f", "Close: %.2f"))
                            {
                                configChanged = true;
                            }
                        }
                    }

                    if (ImGui::Button("Delete Transition"))
                    {
                        transitionToRemove = eventTag;
                    }

                    ImGui::Separator();
                    ImGui::PopID();
                }

                if (!transitionToRemove.empty())
                {
                    cfg.transitions.erase(transitionToRemove);
                    configChanged = true;
                }

                static char newEventTagBuf[64] = "OnAttack";
                static char newTargetStateBuf[64] = "Slash1";
                ImGui::InputText("New Event Key", newEventTagBuf, sizeof(newEventTagBuf));
                ImGui::InputText("New Target State", newTargetStateBuf, sizeof(newTargetStateBuf));
                if (ImGui::Button("+ Add Transition Link"))
                {
                    if (strlen(newEventTagBuf) > 0 && strlen(newTargetStateBuf) > 0)
                    {
                        TransitionData tData;
                        tData.targetState = newTargetStateBuf;
                        tData.triggerEvent = newEventTagBuf;
                        tData.blendDuration = 0.2f;
                        cfg.transitions[newEventTagBuf] = tData;
                        configChanged = true;
                    }
                }

                ImGui::TreePop();
            }

            bool isComboState = (cfg.stateType == "OneHand" || !cfg.comboAnimationNames.empty() || !cfg.comboEndTimes.empty());
            if (isComboState && ImGui::TreeNode("Combo Settings (Multi-Stage)"))
            {
                size_t stageCount = cfg.comboAnimationNames.size();
                if (stageCount == 0 && !cfg.comboEndTimes.empty())
                {
                    stageCount = cfg.comboEndTimes.size();
                }

                int toRemoveIndex = -1;
                for (size_t i = 0; i < stageCount; ++i)
                {
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::Text("Stage %zu:", i + 1);

                    // Animation name
                    if (i < cfg.comboAnimationNames.size())
                    {
                        char comboAnimBuf[64];
                        strcpy_s(comboAnimBuf, cfg.comboAnimationNames[i].c_str());
                        if (ImGui::InputText("Anim Name", comboAnimBuf, sizeof(comboAnimBuf)))
                        {
                            cfg.comboAnimationNames[i] = comboAnimBuf;
                            configChanged = true;
                        }
                    }

                    // Window Start
                    if (i >= cfg.comboWindowStarts.size())
                    {
                        cfg.comboWindowStarts.resize(i + 1, 1.0f);
                    }
                    if (ImGui::DragFloat("Window Open", &cfg.comboWindowStarts[i], 0.05f, 0.0f, 10.0f))
                        configChanged = true;

                    // Stage End
                    if (i >= cfg.comboEndTimes.size())
                    {
                        cfg.comboEndTimes.resize(i + 1, 1.5f);
                    }
                    if (ImGui::DragFloat("Stage End", &cfg.comboEndTimes[i], 0.05f, 0.0f, 10.0f))
                        configChanged = true;

                    // Blend duration
                    if (i >= cfg.comboBlendDurations.size())
                    {
                        cfg.comboBlendDurations.resize(i + 1, 0.1f);
                    }
                    if (ImGui::DragFloat("Blend In", &cfg.comboBlendDurations[i], 0.02f, 0.0f, 2.0f))
                        configChanged = true;

                    if (ImGui::Button("Remove Stage"))
                    {
                        toRemoveIndex = static_cast<int>(i);
                    }

                    ImGui::Separator();
                    ImGui::PopID();
                }

                if (toRemoveIndex >= 0)
                {
                    if (toRemoveIndex < static_cast<int>(cfg.comboAnimationNames.size()))
                        cfg.comboAnimationNames.erase(cfg.comboAnimationNames.begin() + toRemoveIndex);
                    if (toRemoveIndex < static_cast<int>(cfg.comboWindowStarts.size()))
                        cfg.comboWindowStarts.erase(cfg.comboWindowStarts.begin() + toRemoveIndex);
                    if (toRemoveIndex < static_cast<int>(cfg.comboEndTimes.size()))
                        cfg.comboEndTimes.erase(cfg.comboEndTimes.begin() + toRemoveIndex);
                    if (toRemoveIndex < static_cast<int>(cfg.comboBlendDurations.size()))
                        cfg.comboBlendDurations.erase(cfg.comboBlendDurations.begin() + toRemoveIndex);
                    configChanged = true;
                }

                if (ImGui::Button("+ Add Combo Stage"))
                {
                    std::string newAnim = "Slash" + std::to_string(cfg.comboAnimationNames.size() + 1);
                    cfg.comboAnimationNames.push_back(newAnim);
                    cfg.comboWindowStarts.push_back(1.0f);
                    cfg.comboEndTimes.push_back(1.5f);
                    cfg.comboBlendDurations.push_back(0.1f);
                    configChanged = true;
                }

                if (ImGui::DragFloat("Combo Exit Blend", &cfg.comboExitBlendDuration, 0.02f, 0.0f, 2.0f))
                    configChanged = true;

                ImGui::TreePop();
            }

            if (ImGui::Button("Delete This State", ImVec2(-1, 30)))
            {
                stateToRemove = m_selectedNodeName;
            }
            ImGui::PopID();
        }

        if (!stateToRemove.empty())
        {
            m_stateConfigs.erase(stateToRemove);
            m_selectedNodeName = "";
            configChanged = true;
        }

        static char newStateNameBuf[64] = "Slash4";
        ImGui::Separator();
        ImGui::InputText("New State Name", newStateNameBuf, sizeof(newStateNameBuf));
        if (ImGui::Button("+ Add New Combat State"))
        {
            if (strlen(newStateNameBuf) > 0 && !m_stateConfigs.contains(newStateNameBuf))
            {
                StateConfig newCfg;
                newCfg.stateName = newStateNameBuf;
                newCfg.stateType = "DataDriven";
                newCfg.animationName = newStateNameBuf;
                newCfg.isAttack = true;
                newCfg.stateDuration = 1.0f;
                TransitionData exitT;
                exitT.targetState = "Idle";
                exitT.hasExitTime = true;
                exitT.blendDuration = 0.2f;
                newCfg.transitions["Exit"] = exitT;

                m_stateConfigs[newStateNameBuf] = newCfg;
                m_selectedNodeName = newStateNameBuf;
                configChanged = true;
            }
        }

        if (configChanged)
        {
            RebuildAllStates();
        }
    }
}
#else
void HEIN::CombatStateMachineComponent::RenderNodeGraph() {}
void HEIN::CombatStateMachineComponent::RenderStateDetailsWindow() {}
void HEIN::CombatStateMachineComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
} // namespace HEIN
