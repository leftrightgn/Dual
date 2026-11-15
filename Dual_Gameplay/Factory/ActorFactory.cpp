#include "pch.h"
#include "ActorFactory.h"
#include "BehaviourTree/BTAttackNode.h"
#include "BehaviourTree/BTChaseNode.h"
#include "BehaviourTree/BTCheckActionCooldown.h"
#include "BehaviourTree/BTCheckDistance.h"
#include "BehaviourTree/BTCheckHealth.h"
#include "BehaviourTree/BTCheckTargetStance.h"
#include "BehaviourTree/BTCheckTetherNode.h"
#include "BehaviourTree/BTCooldownDecorator.h"
#include "BehaviourTree/BTDodgeNode.h"
#include "BehaviourTree/BTIdleNode.h"
#include "BehaviourTree/BTReturnToSpawnNode.h"
#include "BehaviourTree/BTStrafeNode.h"

#include "BlackBoard/CombatBlackBoard.h"
#include "BlackBoard/PlayerBlackBoard.h"
#include "BlackBoard/BossBlackBoard.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/PlayerInputComponent.h"
#include "Components/PossessableComponent.h"
#include "Components/ProjectileEmitterComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Components/GameFlowStateMachineComponent.h"
#include "Components/EncounterTriggerComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/BehaviourTree/BTSelector.h"
#include "../../External/Engine/BehaviourTree/BTSequence.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/System/DamageSystem.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Components/BoneLinkComponent.h"
#include "../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/MeshColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/OBBColliderComponent.h"
#include "../../External/Engine/Components/DamageDealerComponent.h"
#include "../../External/Engine/Components/GaugeComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ProceduralAnimationComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/SocketComponent.h"
#include "../../External/Engine/Components/StaticModelComponent.h"
#include "../../External/Engine/Components/TargetTrackingComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/TwoBoneLinkComponent.h"
#include "../../External/Engine/Factory/ComponentFactory.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"
#include <utility>

namespace HEIN
{
HEIN::ActorID HEIN::ActorFactory::CreateStage(ActorManager& actorManager, GameContext& gameContext)
{
    // STAGE ROOT
    HEIN::Actor* stageRoot = actorManager.CreateActor(L"StageRoot");
    HEIN::TransformComponent* rootTran = stageRoot->AddComponent<HEIN::TransformComponent>();
    rootTran->SetPosition(DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f));
    rootTran->SetScale(DirectX::SimpleMath::Vector3(10.0f));

    // FLOOR CHILD 
    HEIN::Actor* floorActor = actorManager.CreateActor(L"Floor");
    floorActor->AddComponent<HEIN::TransformComponent>();

    HEIN::StaticModelComponent* floorModel = floorActor->AddComponent<HEIN::StaticModelComponent>();
    floorModel->Initialize(gameContext, L"Resources/Models/stage/floor1.sdkmesh", L"Resources/Models/stage");
    floorModel->m_castShadows = false;
    HEIN::MeshColliderComponent* floorPhysics = floorActor->AddComponent<HEIN::MeshColliderComponent>();
    floorPhysics->LoadFromObj(L"Resources/Models/stage/floor1.obj");
    floorPhysics->SetCollisionLayer(CollisionLayer::Layer_Environment | CollisionLayer::Layer_Ground);
    floorPhysics->SetColliderTag(L"Ground");
    // Link Floor to Root
    floorActor->SetParent(stageRoot->GetID());
    stageRoot->AddChild(floorActor->GetID());

    stageRoot->Start();
    floorActor->Start();

    return stageRoot->GetID();
}

void HEIN::ActorFactory::RegisterGameComponents()
{
    ComponentFactory::Initialize();
    ComponentFactory::RegisterComponent<CombatStateMachineComponent>("CombatStateMachineComponent");
    ComponentFactory::RegisterComponent<BehaviourTreeComponent>("BehaviourTreeComponent");
    ComponentFactory::RegisterComponent<CharacterMovementComponent>("CharacterMovementComponent");
    ComponentFactory::RegisterComponent<PlayerInputComponent>("PlayerInputComponent");
    ComponentFactory::RegisterComponent<CombatBlackBoard>("CombatBlackBoard");
    ComponentFactory::RegisterComponent<PlayerBlackBoard>("PlayerBlackBoard");
    ComponentFactory::RegisterComponent<BossBlackBoard>("BossBlackBoard");
    ComponentFactory::RegisterComponent<PossessableComponent>("PossessableComponent");
    ComponentFactory::RegisterComponent<ProjectileEmitterComponent>("ProjectileEmitterComponent");
    ComponentFactory::RegisterComponent<ShockwaveEmitterComponent>("ShockwaveEmitterComponent");
    ComponentFactory::RegisterComponent<GameFlowStateMachineComponent>("GameFlowStateMachineComponent");
    ComponentFactory::RegisterComponent<EncounterTriggerComponent>("EncounterTriggerComponent");

    // UI pulls Stamina and Mana from PlayerBlackBoard or CombatBlackBoard
    GaugeComponent::SetExternalSyncHandler([](Actor* target, GaugeType type, float& outCurrent, float& outMax) -> bool {
        if (!target) return false;
        auto* playerBB = target->GetComponent<PlayerBlackBoard>();
        auto* bb = target->GetComponent<CombatBlackBoard>();

        if (type == GaugeType::Custom)
        {
            if (bb && bb->useMana)
            {
                outCurrent = std::max(0.0f, bb->currentMana);
                outMax = bb->maxMana;
                return true;
            }
            return false;
        }

        if (type == GaugeType::Stamina || type == GaugeType::Block || type == GaugeType::Dodge)
        {
            if (playerBB)
            {
                outCurrent = std::max(0.0f, playerBB->currentBlockStamina);
                outMax = playerBB->maxBlockStamina;
                return true;
            }
            else if (bb)
            {
                if (bb->useMana && !bb->hasGuardCapability && !bb->useStamina)
                {
                    outCurrent = std::max(0.0f, bb->currentMana);
                    outMax = bb->maxMana;
                }
                else
                {
                    outCurrent = std::max(0.0f, bb->currentStamina);
                    outMax = bb->maxStamina;
                }
                return true;
            }
            return false;
        }
        return false;
    });

    // Intercept damage for blocking states, hit stun, and dynamic physical knockback
    DamageSystem::SetDamageInterceptor([](Actor* attacker, Actor* victim, DamageDealerComponent* dealer, float& damage) -> bool {
        if (!victim) return true;
        auto* sm = victim->GetComponent<CombatStateMachineComponent>();
        auto* bb = victim->GetComponent<CombatBlackBoard>();
        auto* playerBB = victim->GetComponent<PlayerBlackBoard>();

        bool isBlocked = false;
        bool isParried = false;
        bool applyDamage = true;
        bool skipHitStun = false;

        // Block cooldown active: this hit belongs to a swing already blocked.
        // Ignore it completely (no damage, no stamina cost, no knockback).
        if (playerBB && playerBB->blockCooldownTimer > 0.0f)
        {
            return false;
        }

        // Data-Driven Attacker State Evaluation (No string matching!)
        CombatStateMachineComponent* attackerSM = attacker ? attacker->GetComponent<CombatStateMachineComponent>() : nullptr;
        BossBlackBoard* attackerBossBB = attacker ? attacker->GetComponent<BossBlackBoard>() : nullptr;
        PlayerBlackBoard* attackerPlayerBB = attacker ? attacker->GetComponent<PlayerBlackBoard>() : nullptr;
        const StateConfig* attackerConfig = attackerSM ? attackerSM->GetCurrentStateConfig() : nullptr;
        CombatStateType attackerStateType = attackerConfig ? attackerConfig->stateTypeEnum : CombatStateType::Normal;

        bool isHeavyAttack = (attackerConfig && attackerConfig->staminaDamage >= GameConstants::Combat::HeavyAttackStaminaThreshold);
        bool isComboFinisher = (attackerStateType == CombatStateType::ComboFinisher) ||
                               (attackerConfig && attackerConfig->comboPermutationStep >= 3);
        bool isGuardCounterAttack = (attackerSM && attackerSM->IsGuardCounter()) || (attackerStateType == CombatStateType::GuardCounter);

        float baseStaminaDamage = attackerConfig ? attackerConfig->staminaDamage : GameConstants::Combat::DefaultStaminaDamage;

        // Process Block / Parry (Elden Ring 4 Defensive Tiers)
        float baseForce = dealer ? dealer->GetKnockbackForce() : GameConstants::Combat::DefaultKnockbackForce;
        if (baseForce <= 0.0f) baseForce = GameConstants::Combat::DefaultKnockbackForce;
        float impulseMagnitude = baseForce;

        if (sm && sm->IsBlocking() && playerBB && !playerBB->isBlockBroken && playerBB->currentBlockStamina > 0.0f)
        {
            isBlocked = true;
            playerBB->blockCooldownTimer = playerBB->blockCooldownDuration;

            bool isTierA = (playerBB->blockActiveTimer <= playerBB->parryActiveWindow && playerBB->parryLockoutTimer <= 0.0f);
            bool isTierB = !isTierA && (
                (playerBB->blockActiveTimer > playerBB->parryActiveWindow && playerBB->blockActiveTimer <= playerBB->partialParryWindow) ||
                (playerBB->blockActiveTimer <= playerBB->partialParryWindow && playerBB->parryLockoutTimer > 0.0f)
            );

            if (isTierA)
            {
                // Tier A - Spontaneous Deflect / Perfect Parry
                applyDamage = false;
                isParried = true;
                impulseMagnitude = 0.0f; // Zero pushback

                // Restore stamina from data config
                playerBB->currentBlockStamina = std::fmin(playerBB->maxBlockStamina, playerBB->currentBlockStamina + playerBB->parryStaminaRestore);

                // Increment deflectStacks (up to maxDeflectStacks) and open guardCounterWindowTimer
                playerBB->deflectStacks = std::min(playerBB->maxDeflectStacks, playerBB->deflectStacks + 1);
                playerBB->guardCounterWindowTimer = playerBB->guardCounterWindowDuration;

                if (dealer)
                {
                    dealer->SetHitstopFrames(playerBB->parryHitstopFrames);
                }

                // Multi-Parry Boss Logic (Data-driven HP threshold and required parries)
                if (attackerBossBB)
                {
                    attackerBossBB->currentParryCount++;
                    attackerBossBB->parryDecayTimer = attackerBossBB->parryDecayDelay;

                    float maxHp = attackerBossBB->maxHealth;
                    float curHp = attackerBossBB->currentHealth;
                    if (auto* attackerHealth = attacker->GetComponent<HealthComponent>())
                    {
                        maxHp = attackerHealth->GetMaxHealth();
                        curHp = attackerHealth->GetCurrentHealth();
                    }
                    float hpPct = (maxHp > 0.0f) ? (curHp / maxHp) : 1.0f;
                    int requiredParries = (hpPct <= attackerBossBB->phase2HealthThresholdPct)
                        ? attackerBossBB->phase2ParriesRequired
                        : attackerBossBB->parriesRequiredForStagger;
                    if (attackerBossBB->currentParryCount >= requiredParries)
                    {
                        attackerBossBB->currentParryCount = 0;
                        Messenger::GetInstance()->Notify(attacker->GetID(), Message::HIT_STUN);
                    }
                    else
                    {
                        // If currentParryCount < requiredParries, Boss continues combo uninterrupted
                        if (auto* attBB = attacker->GetComponent<CombatBlackBoard>())
                        {
                            attBB->lastAttackHit = true;
                        }
                        Messenger::GetInstance()->Notify(attacker->GetID(), Message::ATTACK_HIT_CONFIRMED);
                    }
                }
                else if (attacker)
                {
                    Messenger::GetInstance()->Notify(attacker->GetID(), Message::HIT_STUN);
                }
            }
            else if (isTierB)
            {
                // Tier B - Partial Parry Fallback (Configurable ratios)
                float partialStaminaCost = baseStaminaDamage * playerBB->partialParryStaminaMultiplier;
                playerBB->currentBlockStamina -= partialStaminaCost;

                if (playerBB->currentBlockStamina <= 0.0f)
                {
                    // Tier D - Guard Break Fallback
                    playerBB->currentBlockStamina = 0.0f;
                    playerBB->isBlockBroken = true;
                    playerBB->guardCounterWindowTimer = 0.0f;
                    playerBB->deflectStacks = 0;
                    playerBB->staminaRegenDelayTimer = playerBB->guardBreakDelayTimer;

                    damage = damage * playerBB->guardBreakChipDamageRatio;
                    applyDamage = true;
                    skipHitStun = false;
                    isBlocked = false;

                    if (sm)
                    {
                        sm->ChangeState("Stun", GameConstants::Combat::StunStateTransitionDuration);
                    }
                    Messenger::GetInstance()->Notify(victim->GetID(), Message::HIT_STUN);
                    impulseMagnitude = baseForce * playerBB->guardBreakPushbackMultiplier;
                }
                else
                {
                    // Mitigate damage with configurable chip damage ratio
                    auto* health = victim->GetComponent<HealthComponent>();
                    if (health)
                    {
                        health->ApplyDamage(damage * playerBB->partialParryChipDamageRatio);
                    }
                    applyDamage = false;
                    skipHitStun = true;
                    impulseMagnitude = baseForce * playerBB->partialParryPushbackMultiplier;
                    playerBB->guardCounterWindowTimer = 0.0f;
                    playerBB->staminaRegenDelayTimer = playerBB->partialParryRegenDelay;

                    if (attacker)
                    {
                        if (auto* attBB = attacker->GetComponent<CombatBlackBoard>())
                        {
                            attBB->lastAttackHit = true;
                        }
                        Messenger::GetInstance()->Notify(attacker->GetID(), Message::ATTACK_HIT_CONFIRMED);
                    }
                }
            }
            else
            {
                // Tier C - Standard Guard
                float staminaLost = baseStaminaDamage * (1.0f - (playerBB->guardBoost / GameConstants::Combat::GuardPercentDivisor));
                playerBB->currentBlockStamina -= staminaLost;

                if (attacker)
                {
                    if (auto* attBB = attacker->GetComponent<CombatBlackBoard>())
                    {
                        attBB->lastAttackHit = true;
                    }
                    Messenger::GetInstance()->Notify(attacker->GetID(), Message::ATTACK_HIT_CONFIRMED);
                }

                if (playerBB->currentBlockStamina <= 0.0f)
                {
                    // Tier D - Guard Break
                    playerBB->currentBlockStamina = 0.0f;
                    playerBB->isBlockBroken = true;
                    playerBB->guardCounterWindowTimer = 0.0f;
                    playerBB->deflectStacks = 0;
                    playerBB->staminaRegenDelayTimer = playerBB->guardBreakDelayTimer;

                    damage = damage * playerBB->guardBreakChipDamageRatio;
                    applyDamage = true;
                    skipHitStun = false;
                    isBlocked = false;

                    if (sm)
                    {
                        sm->ChangeState("Stun", GameConstants::Combat::StunStateTransitionDuration);
                    }
                    Messenger::GetInstance()->Notify(victim->GetID(), Message::HIT_STUN);
                    impulseMagnitude = baseForce * playerBB->guardBreakPushbackMultiplier;
                }
                else
                {
                    applyDamage = false;
                    skipHitStun = true;
                    playerBB->staminaRegenDelayTimer = playerBB->blockRegenDelay;

                    if (isHeavyAttack)
                    {
                        // Heavy slam: heavy pushback, disables Guard Counter
                        impulseMagnitude = baseForce * playerBB->heavyBlockPushbackMultiplier;
                        playerBB->guardCounterWindowTimer = 0.0f;
                    }
                    else
                    {
                        // Normal combo swings: reduced block pushback, open Guard Counter window
                        impulseMagnitude = baseForce * playerBB->blockPushbackMultiplier;
                        playerBB->guardCounterWindowTimer = playerBB->guardCounterWindowDuration;
                    }
                }
            }

            if (bb) bb->consecutiveHitsTaken = 0;
        }

        // Calculate direction from attacker to victim along horizontal ground plane
        DirectX::SimpleMath::Vector3 dir = DirectX::SimpleMath::Vector3::Zero;
        auto* victimTrans = victim->GetComponent<TransformComponent>();
        auto* attackerTrans = attacker ? attacker->GetComponent<TransformComponent>() : nullptr;

        if (victimTrans && attackerTrans)
        {
            dir = victimTrans->GetPosition() - attackerTrans->GetPosition();
            dir.y = 0.0f;
        }

        if (dir.LengthSquared() > 0.0001f)
        {
            dir.Normalize();
        }
        else if (attackerTrans)
        {
            dir = attackerTrans->GetForward();
            dir.y = 0.0f;
            if (dir.LengthSquared() > 0.0001f)
                dir.Normalize();
            else
                dir = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 1.0f);
        }
        else
        {
            dir = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 1.0f);
        }

        // Anti-combo enemy burst: if enemy takes 3 consecutive unblocked hits, reset counter, push attacker away with -60.0f radial impulse, and skip hit-stun
        if (!isBlocked && bb)
        {
            bb->consecutiveHitsTaken++;
            if (bb->consecutiveHitsTaken >= 3)
            {
                bb->consecutiveHitsTaken = 0;
                skipHitStun = true;

                if (attacker)
                {
                    DirectX::SimpleMath::Vector3 burstImpulse = -dir * 60.0f;
                    if (auto* attMoveComp = attacker->GetComponent<CharacterMovementComponent>())
                    {
                        attMoveComp->ApplyImpulse(burstImpulse);
                    }
                    else if (auto* attRb = attacker->GetComponent<RigidBodyComponent>())
                    {
                        attRb->SetHorizontalVelocity(attRb->GetVelocity() + burstImpulse);
                    }
                }
            }
        }

        // Guard Counter Damage & Stance Bonus (When Player Hits Boss / Enemy)
        if (isGuardCounterAttack)
        {
            if (attackerPlayerBB)
            {
                impulseMagnitude *= (1.5f + 0.20f * attackerPlayerBB->deflectStacks);
                attackerPlayerBB->deflectStacks = 0;
            }
            if (dealer)
            {
                int gcHitstop = attackerPlayerBB ? attackerPlayerBB->guardCounterHitstopFrames : 9;
                dealer->SetHitstopFrames(gcHitstop);
            }
            Messenger::GetInstance()->Notify(victim->GetID(), Message::HIT_STUN);
            skipHitStun = false;
        }

        // Sync per-state Hitstop frames on dealer
        if (attackerSM && dealer && !isGuardCounterAttack)
        {
            int stateHitstop = attackerSM->GetCurrentHitstopFrames();
            if (isComboFinisher)
            {
                int finFreeze = attackerPlayerBB ? attackerPlayerBB->comboFinisherHitstopFrames : 8;
                stateHitstop = std::max(stateHitstop, finFreeze); // 3rd-hit combo finisher freeze across all 6 permutations
            }
            if (isParried)
            {
                int parryFreeze = playerBB ? playerBB->parryHitstopFrames : 8;
                stateHitstop = std::max(stateHitstop, parryFreeze); // Crisp parry freeze
            }
            dealer->SetHitstopFrames(stateHitstop);
        }

        if (!isBlocked && !skipHitStun)
        {
            Messenger::GetInstance()->Notify(victim->GetID(), Message::HIT_STUN);
        }

        if (!isBlocked && !isParried && !isGuardCounterAttack)
        {
            if (isHeavyAttack)
            {
                impulseMagnitude *= 1.4f; // Heavy attack impact bonus
            }
        }

        DirectX::SimpleMath::Vector3 impulse = dir * impulseMagnitude;

        // Grounded physical knockback (purely horizontal along ground plane)

        if (isParried)
        {
            impulse = DirectX::SimpleMath::Vector3::Zero;
        }

        if (auto* moveComp = victim->GetComponent<CharacterMovementComponent>())
        {
            moveComp->ApplyImpulse(impulse);
        }
        else if (auto* rb = victim->GetComponent<RigidBodyComponent>())
        {
            rb->SetHorizontalVelocity(rb->GetVelocity() + impulse);
        }

        // Trigger 3D Combat Impact VFX via physical collision payload
        if (auto* particleComp = victim->GetComponent<HEIN::ParticleComponent>())
        {
            DirectX::SimpleMath::Vector3 contactPos = (dealer && dealer->GetLastContactPoint() != DirectX::SimpleMath::Vector3::Zero)
                ? dealer->GetLastContactPoint()
                : (victimTrans ? (victimTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, particleComp->GetImpactHeightOffset(), 0.0f)) : DirectX::SimpleMath::Vector3::Zero);

            DirectX::SimpleMath::Vector3 impactNormal = (dealer && dealer->GetLastContactNormal() != DirectX::SimpleMath::Vector3::Zero)
                ? -dealer->GetLastContactNormal()
                : -dir;

            float vfxIntensity = 1.0f;
            if (isHeavyAttack || isComboFinisher)
            {
                vfxIntensity = 1.45f;
            }
            if (isGuardCounterAttack || isParried)
            {
                vfxIntensity = 1.65f;
            }

            HEIN::CombatImpactDesc impact;
            impact.contactPoint  = contactPos;
            impact.contactNormal = impactNormal;
            impact.intensity     = vfxIntensity;

            if (isParried)
            {
                impact.impactType = HEIN::CombatImpactType::Parry;
            }
            else if (isBlocked)
            {
                impact.impactType = (playerBB && playerBB->currentBlockStamina <= 0.0f)
                    ? HEIN::CombatImpactType::GuardBreak
                    : HEIN::CombatImpactType::Block;
            }
            else
            {
                impact.impactType    = HEIN::CombatImpactType::Damage;
                impact.contactNormal = dir;
            }

            particleComp->OnCombatImpact(impact);
        }

        // Dispatch reactive combat impact audio (clash with BGM ducking, shield block, guard break, or flesh hit)
        SoundComponent* impactSoundComp = victim->GetComponent<SoundComponent>();
        if (!impactSoundComp && attacker)
        {
            impactSoundComp = attacker->GetComponent<SoundComponent>();
        }
        if (impactSoundComp)
        {
            float audioIntensity = 1.0f;
            if (isHeavyAttack || isComboFinisher)
            {
                audioIntensity = 1.2f;
            }
            if (isGuardCounterAttack || isParried)
            {
                audioIntensity = 1.3f;
            }

            if (isParried)
            {
                impactSoundComp->PlayCombatImpact(CombatImpactSoundType::ParryClash, audioIntensity);
            }
            else if (playerBB && playerBB->isBlockBroken)
            {
                impactSoundComp->PlayCombatImpact(CombatImpactSoundType::GuardBreak, audioIntensity);
            }
            else if (isBlocked)
            {
                impactSoundComp->PlayCombatImpact(CombatImpactSoundType::BlockGuard, audioIntensity);
            }
            else if (applyDamage)
            {
                impactSoundComp->PlayCombatImpact(
                    (isHeavyAttack || isComboFinisher || isGuardCounterAttack)
                        ? CombatImpactSoundType::HeavyHit
                        : CombatImpactSoundType::FleshHit,
                    audioIntensity
                );
            }
        }

        return applyDamage;
    });
}

void HEIN::ActorFactory::SetupEnemyAI(Actor* enemyActor, ActorManager* actorManager, HEIN::ActorID targetID)
{
    if (!enemyActor || !actorManager) return;

    auto* enemyBB = enemyActor->GetComponent<HEIN::CombatBlackBoard>();
    if (!enemyBB)
    {
        enemyBB = enemyActor->AddComponent<HEIN::CombatBlackBoard>();
    }
    const float preferredRange = (enemyBB && enemyBB->preferredCombatRange > 1.0f)
        ? enemyBB->preferredCombatRange
        : GameConstants::BossAI::ChaseArrivalDistance;
    const float maxAtkRange = (enemyBB && enemyBB->maxAttackRange > 1.0f)
        ? enemyBB->maxAttackRange
        : GameConstants::BossAI::ComboAttackDistance;
    const float heavyRange = std::max(
        maxAtkRange,
        maxAtkRange * (GameConstants::BossAI::HeavyAttackDistance / GameConstants::BossAI::ComboAttackDistance));
    const float guardBreakRange = std::min(heavyRange, GameConstants::BossAI::CloseGuardBreakDistance);
    const float strafeRange = std::max(preferredRange + 10.0f, GameConstants::BossAI::StrafeDistance);

    if (!enemyActor->GetComponent<HEIN::TargetTrackingComponent>())
    {
        enemyActor->AddComponent<HEIN::TargetTrackingComponent>(actorManager, HEIN::ActorType::Player);
    }
    if (!enemyActor->GetComponent<HEIN::ProceduralAnimationComponent>())
    {
        enemyActor->AddComponent<HEIN::ProceduralAnimationComponent>(actorManager);
    }

    std::unique_ptr<HEIN::BTSelector> aiBrain = std::make_unique<HEIN::BTSelector>();

    // ---------------------------------------------------------
    // LEASHING SEQUENCE (Out of Bound Safety)
    // ---------------------------------------------------------
    std::unique_ptr<HEIN::BTSequence> leashSequence = std::make_unique<HEIN::BTSequence>();
    leashSequence->AddChild(std::make_unique<HEIN::BTCheckTetherNode>(60.0f));
    leashSequence->AddChild(std::make_unique<HEIN::BTReturnToSpawnNode>(25.0f));
    aiBrain->AddChild(std::move(leashSequence));

    // ---------------------------------------------------------
    // REACTIVE COUNTER-PLAY
    // ---------------------------------------------------------
    // If the player starts swinging in close quarters, the boss dodge (halved cooldown)
    std::unique_ptr<HEIN::BTSequence> reactiveDodge = std::make_unique<HEIN::BTSequence>();
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, 20.0f));
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCheckTargetStance>(true));  // is targetAttacking
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::ReactiveDodgeCooldown, std::make_unique<HEIN::BTDodgeNode>(GameConstants::BossAI::DodgeActionDuration)));
    aiBrain->AddChild(std::move(reactiveDodge));

    // ---------------------------------------------------------
    // Enraged Berserker (Health <= 50%)
    // ---------------------------------------------------------
    std::unique_ptr<HEIN::BTSequence> phase2Branch = std::make_unique<HEIN::BTSequence>();
    phase2Branch->AddChild(std::make_unique<HEIN::BTCheckHealth>(0.0f, GameConstants::BossAI::Phase2HealthThreshold));

    std::unique_ptr<HEIN::BTSelector> phase2Combat = std::make_unique<HEIN::BTSelector>();

    // Shield-Crush Heavy Attack (If player is blocking in close range)
    std::unique_ptr<HEIN::BTSequence> p2GuardBreak = std::make_unique<HEIN::BTSequence>();
    p2GuardBreak->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, guardBreakRange));
    p2GuardBreak->AddChild(std::make_unique<HEIN::BTCheckTargetStance>(CombatStance::Blocking));
    p2GuardBreak->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p2GuardBreak->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P2GuardBreakCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::HeavyAttackDuration, guardBreakRange, true, GameConstants::BossAI::Phase2AttackPacingCooldown)));
    phase2Combat->AddChild(std::move(p2GuardBreak));

    // Heavy Attack Ground Slam Mix-Up
    std::unique_ptr<HEIN::BTSequence> p2Heavy = std::make_unique<HEIN::BTSequence>();
    p2Heavy->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, heavyRange));
    p2Heavy->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p2Heavy->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P2HeavyCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::HeavyAttackDuration, heavyRange, true, GameConstants::BossAI::Phase2AttackPacingCooldown)));
    phase2Combat->AddChild(std::move(p2Heavy));

    // Relentless 3-Hit Combo Chain
    std::unique_ptr<HEIN::BTSequence> p2Combo = std::make_unique<HEIN::BTSequence>();
    p2Combo->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, maxAtkRange));
    p2Combo->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p2Combo->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P2ComboCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::ComboAttackDuration, maxAtkRange, false, GameConstants::BossAI::Phase2AttackPacingCooldown)));
    phase2Combat->AddChild(std::move(p2Combo));

    // Tactical Strafe & Repositioning at preferred combat distance during pacing cooldown
    std::unique_ptr<HEIN::BTSequence> p2Strafe = std::make_unique<HEIN::BTSequence>();
    p2Strafe->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, strafeRange));
    p2Strafe->AddChild(std::make_unique<HEIN::BTStrafeNode>(GameConstants::BossAI::Phase2StrafeSpeed, preferredRange, GameConstants::BossAI::Phase2StrafeDuration, true));
    phase2Combat->AddChild(std::move(p2Strafe));

    // Gap closer stops at archetype's preferredCombatRange
    phase2Combat->AddChild(std::make_unique<HEIN::BTChaseNode>(preferredRange, GameConstants::BossAI::Phase2ChaseSpeed, true));

    phase2Branch->AddChild(std::move(phase2Combat));
    aiBrain->AddChild(std::move(phase2Branch));

    // ---------------------------------------------------------
    // Calculated Duelist (Health > 50%)
    // ---------------------------------------------------------
    std::unique_ptr<HEIN::BTSequence> phase1Branch = std::make_unique<HEIN::BTSequence>();
    phase1Branch->AddChild(std::make_unique<HEIN::BTCheckHealth>(GameConstants::BossAI::Phase2HealthThreshold, 1.0f));

    std::unique_ptr<HEIN::BTSelector> phase1Combat = std::make_unique<HEIN::BTSelector>();

    // Shield-Crush Heavy Attack (Punish player turtling behind guard)
    std::unique_ptr<HEIN::BTSequence> p1GuardBreak = std::make_unique<HEIN::BTSequence>();
    p1GuardBreak->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, guardBreakRange));
    p1GuardBreak->AddChild(std::make_unique<HEIN::BTCheckTargetStance>(CombatStance::Blocking));
    p1GuardBreak->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p1GuardBreak->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P1GuardBreakCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::HeavyAttackDuration, guardBreakRange, true, GameConstants::BossAI::Phase1AttackPacingCooldown)));
    phase1Combat->AddChild(std::move(p1GuardBreak));

    // Heavy Attack Ground Slam / Special Attack Mix-Up
    std::unique_ptr<HEIN::BTSequence> p1Heavy = std::make_unique<HEIN::BTSequence>();
    p1Heavy->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, heavyRange));
    p1Heavy->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p1Heavy->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P1HeavyCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::HeavyAttackDuration, heavyRange, true, GameConstants::BossAI::Phase1AttackPacingCooldown)));
    phase1Combat->AddChild(std::move(p1Heavy));

    // Primary Attack / Combo Strike
    std::unique_ptr<HEIN::BTSequence> p1Combo = std::make_unique<HEIN::BTSequence>();
    p1Combo->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, maxAtkRange));
    p1Combo->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    p1Combo->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::P1ComboCooldown, std::make_unique<HEIN::BTAttackNode>(GameConstants::BossAI::ComboAttackDuration, maxAtkRange, false, GameConstants::BossAI::Phase1AttackPacingCooldown)));
    phase1Combat->AddChild(std::move(p1Combo));

    // Tactical Strafe & Repositioning at preferred combat distance during pacing cooldown
    std::unique_ptr<HEIN::BTSequence> p1Strafe = std::make_unique<HEIN::BTSequence>();
    p1Strafe->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, strafeRange));
    p1Strafe->AddChild(std::make_unique<HEIN::BTStrafeNode>(GameConstants::BossAI::Phase1StrafeSpeed, preferredRange, GameConstants::BossAI::Phase1StrafeDuration, true));
    phase1Combat->AddChild(std::move(p1Strafe));

    // Deliberate pursuit stops at archetype's preferredCombatRange
    phase1Combat->AddChild(std::make_unique<HEIN::BTChaseNode>(preferredRange, GameConstants::BossAI::Phase1ChaseSpeed, true));

    phase1Branch->AddChild(std::move(phase1Combat));
    aiBrain->AddChild(std::move(phase1Branch));

    // =========================================================================
    // FALLBACK IDLE
    // =========================================================================
    aiBrain->AddChild(std::make_unique<HEIN::BTIdleNode>());

    HEIN::BehaviourTreeComponent* btComp = enemyActor->GetComponent<HEIN::BehaviourTreeComponent>();
    if (!btComp)
    {
        btComp = enemyActor->AddComponent<HEIN::BehaviourTreeComponent>();
    }
    btComp->Initialize(std::move(aiBrain), actorManager, targetID);
}

void HEIN::ActorFactory::PossessVessel(
    Actor* vessel,
    ActorManager& actorManager,
    GameContext* /*gameContext*/
)
{
    if (!vessel) return;

    vessel->SetActorType(HEIN::ActorType::Player);
    vessel->SetTag(L"Player");

    // Stand upright
    if (auto* transform = vessel->GetComponent<HEIN::TransformComponent>())
    {
        transform->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f));
    }

    // Make mortal: preserve vessel's own current health, only restore if dead
    if (auto* health = vessel->GetComponent<HEIN::HealthComponent>())
    {
        if (health->GetCurrentHealth() <= 0.0f)
        {
            health->SetCurrentHealth(health->GetMaxHealth());
        }
        health->SetGameplayInvincible(false);
    }

    // Ensure GaugeComponent is visible and active for player HUD
    if (auto* gauge = vessel->GetComponent<HEIN::GaugeComponent>())
    {
        gauge->SetVisible(true);
    }

    // Enable procedural animation
    if (auto* procAnim = vessel->GetComponent<HEIN::ProceduralAnimationComponent>())
    {
        procAnim->SetEnabled(true);
    }

    // Ensure PlayerInputComponent exists and is active
    if (!vessel->GetComponent<HEIN::PlayerInputComponent>())
    {
        vessel->AddComponent<HEIN::PlayerInputComponent>(&actorManager);
    }
    // Preserve archetype configuration on existing CombatBlackBoard; fallback only when unconfigured
    HEIN::CombatBlackBoard* bb = vessel->GetComponent<HEIN::CombatBlackBoard>();
    if (!bb)
    {
        bb = vessel->AddComponent<HEIN::PlayerBlackBoard>();
    }
    if (bb)
    {
        const bool isLegacyUnconfigured = (!bb->useMana && !bb->useStamina && !bb->hasGuardCapability);
        if (isLegacyUnconfigured)
        {
            bb->hasGuardCapability = true;
            bb->useStamina = true;
        }
        bb->isBlockBroken = false;
        bb->currentBlockStamina = bb->maxBlockStamina;
        bb->currentStamina = bb->maxStamina;
        bb->currentMana = bb->maxMana;

        if (bb->useMana && !vessel->GetComponent<HEIN::ProjectileEmitterComponent>())
        {
            vessel->AddComponent<HEIN::ProjectileEmitterComponent>(&actorManager);
        }
    }
    if (!vessel->GetComponent<HEIN::CharacterMovementComponent>())
    {
        vessel->AddComponent<HEIN::CharacterMovementComponent>();
    }

    // Ensure vessel has a SoundComponent configured for combat SFX and reactive impact cues
    SoundComponent* vesselSound = vessel->GetComponent<SoundComponent>();
    if (!vesselSound)
    {
        vesselSound = vessel->AddComponent<SoundComponent>();
    }
    if (vesselSound && vesselSound->GetCues().empty())
    {
        bool copiedFromCombatActor = false;
        for (const auto& [id, actorPtr] : actorManager.GetAllActors())
        {
            if (actorPtr && actorPtr.get() != vessel && actorPtr->GetComponent<CombatStateMachineComponent>())
            {
                if (auto* existingSound = actorPtr->GetComponent<SoundComponent>())
                {
                    if (!existingSound->GetCues().empty())
                    {
                        nlohmann::json soundJson = existingSound->Serialize();
                        vesselSound->Deserialize(soundJson);
                        copiedFromCombatActor = true;
                        break;
                    }
                }
            }
        }
        if (!copiedFromCombatActor)
        {
            vesselSound->ApplyCombatCharacterPreset();
        }
    }

    if (auto* rb = vessel->GetComponent<HEIN::RigidBodyComponent>())
    {
        rb->SetKinematic(false);
        rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
    }

    // Switch to Idle animation
    if (auto* model = vessel->GetComponent<HEIN::SkinnedModelComponent>())
    {
        model->ChangeAnimation("Idle");
    }

    // Mark as occupied
    if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
    {
        possessable->SetOccupied(true);
    }

    // Ensure weapon children (e.g. vesselsword) are owned by the possessed body and ready for combat
    for (ActorID childID : vessel->GetChildren())
    {
        if (Actor* child = actorManager.GetActor(childID))
        {
            child->SetOwnerID(vessel->GetID());
            if (auto* socketAttachment = child->GetComponent<HEIN::SocketAttachmentComponent>())
            {
                socketAttachment->SetOwnerTag(vessel->GetTag());
                socketAttachment->Initialize(vessel->GetID(), socketAttachment->GetSocketName());
            }
            if (auto* damageDealer = child->GetComponent<HEIN::DamageDealerComponent>())
            {
                damageDealer->Start();
            }
            if (auto* weaponTrail = child->GetComponent<HEIN::ParticleComponent>())
            {
                weaponTrail->Start();
            }
        }
    }

    vessel->Start();
}

void HEIN::ActorFactory::ReleaseVessel(
    Actor* vessel,
    ActorManager& actorManager
)
{
    if (!vessel) return;

    vessel->SetActorType(HEIN::ActorType::Default);
    vessel->SetTag(L"Vessel");

    if (auto* health = vessel->GetComponent<HEIN::HealthComponent>())
    {
        health->SetGameplayInvincible(true);
    }

    if (auto* gauge = vessel->GetComponent<HEIN::GaugeComponent>())
    {
        gauge->SetVisible(false);
    }

    if (auto* procAnim = vessel->GetComponent<HEIN::ProceduralAnimationComponent>())
    {
        procAnim->SetEnabled(false);
    }

    if (auto* bb = vessel->GetComponent<HEIN::CombatBlackBoard>())
    {
        bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->lookIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
        bb->isAttacking = false;
        bb->isJumping = false;
        bb->isLockedOn = false;
        bb->lockedTargetID = HEIN::INVALID_ACTOR_ID;
    }

    if (auto* tracking = vessel->GetComponent<HEIN::TargetTrackingComponent>())
    {
        tracking->SetLockedOn(false);
        tracking->SetTargetID(HEIN::INVALID_ACTOR_ID);
    }

    if (auto* rb = vessel->GetComponent<HEIN::RigidBodyComponent>())
    {
        rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        rb->SetKinematic(true);
    }

    if (auto* cm = vessel->GetComponent<HEIN::CharacterMovementComponent>())
    {
        cm->ClearImpulse();
    }

    if (auto* sm = vessel->GetComponent<HEIN::CombatStateMachineComponent>())
    {
        sm->ChangeState("Idle", 0.1f);
        sm->ApplyPendingState();
    }

    if (auto* model = vessel->GetComponent<HEIN::SkinnedModelComponent>())
    {
        model->ChangeAnimation("Idle");
    }

    for (ActorID childID : vessel->GetChildren())
    {
        if (Actor* child = actorManager.GetActor(childID))
        {
            if (auto* damageDealer = child->GetComponent<HEIN::DamageDealerComponent>())
            {
                damageDealer->SetActive(false);
            }
        }
    }

    if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
    {
        possessable->SetOccupied(false);
    }

    actorManager.InvalidateComponentCache();
}
} // namespace HEIN
