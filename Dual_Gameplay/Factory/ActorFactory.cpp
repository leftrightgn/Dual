#include "pch.h"
#include "ActorFactory.h"
#include "Combat/CombatDamageResolver.h"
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
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/QuickSlotHUDComponent.h"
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
#include "../../External/Engine/Components/FactionComponent.h"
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

    BehaviourTreeComponent::SetDefaultInitializer(&ActorFactory::SetupEnemyAI);

    // Configure project-specific faction channel labels for the editor inspector
    FactionComponent::SetChannelName(0, "Player / Ally");
    FactionComponent::SetChannelName(1, "Enemy / Boss");
    FactionComponent::SetChannelName(2, "Faction C / Rival");
    FactionComponent::SetChannelName(3, "Neutral / Prop");

    // UI pulls Stamina and Mana directly from unified CombatBlackBoard
    GaugeComponent::SetExternalSyncHandler([](Actor* target, GaugeType type, float& outCurrent, float& outMax) -> bool {
        if (!target) return false;
        auto* bb = target->GetComponent<CombatBlackBoard>();
        if (!bb) return false;

        if (type == GaugeType::Mana)
        {
            outCurrent = std::max(0.0f, bb->currentMana);
            outMax = bb->maxMana;
            return true;
        }

        if (type == GaugeType::Custom)
        {
            if (bb->useMana)
            {
                outCurrent = std::max(0.0f, bb->currentMana);
                outMax = bb->maxMana;
                return true;
            }
            return false;
        }

        if (type == GaugeType::Stamina || type == GaugeType::Block || type == GaugeType::Dodge)
        {
            if (bb->useMana && !bb->CanGuard() && !bb->useStamina)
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
    });

    // QuickSlotHUDComponent pulls spell slots generically when SlotGroupKey == "Spells"
    QuickSlotHUDComponent::RegisterSlotProvider("Spells", [](Actor* target, const std::string& /*groupKey*/, QuickSlotSyncState& outState) -> bool {
        if (!target) return false;
        auto* bb = target->GetComponent<CombatBlackBoard>();
        if (!bb || bb->spellLoadout.empty()) return false;

        outState.slots.clear();
        outState.slots.reserve(bb->spellLoadout.size());
        for (const auto& spell : bb->spellLoadout)
        {
            QuickSlotDef def;
            def.displayName = spell.displayName;
            if (spell.manaCost > 0.0f)
            {
                char costBuf[32];
                sprintf_s(costBuf, "%.0f", spell.manaCost);
                def.badgeText = costBuf;
            }
            else
            {
                def.badgeText = "FREE";
            }
            def.keybindLabel = spell.keybindLabel;
            def.iconStyle = spell.iconStyle;
            def.iconTexPath = StringUtils::ToWString(spell.iconTexPath);
            def.accentColor = spell.accentColor;
            def.cooldownDuration = spell.cooldownDuration;
            def.cooldownRemaining = spell.cooldownRemaining;
            def.isAffordable = bb->HasAvailableMana(spell.manaCost);
            outState.slots.push_back(std::move(def));
        }
        outState.activeIndex = bb->activeSpellIndex;
        outState.alertFlashTimer = bb->insufficientManaFlashTimer;
        return true;
    });

    // Intercept melee hits and route through unified CombatDamageResolver
    DamageSystem::SetDamageInterceptor([](Actor* attacker, Actor* victim, DamageDealerComponent* dealer, float& damage) -> bool {
        return CombatDamageResolver::ResolveMeleeInterceptor(attacker, victim, dealer, damage);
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

    if (!enemyActor->GetComponent<HEIN::FactionComponent>())
    {
        auto* faction = enemyActor->AddComponent<HEIN::FactionComponent>();
        faction->SetFactionMask(2u);
        faction->SetHostileMask(1u);
        faction->SetTargetable(true);
        faction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f));
    }

    auto* tracking = enemyActor->GetComponent<HEIN::TargetTrackingComponent>();
    if (!tracking)
    {
        tracking = enemyActor->AddComponent<HEIN::TargetTrackingComponent>(actorManager, HEIN::ActorType::Default);
    }
    tracking->SetAutoAcquire(true);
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

    // Configure faction for combat/lock-on without overwriting designer-chosen actor names or HUDs
    auto* faction = vessel->GetComponent<HEIN::FactionComponent>();
    if (!faction) faction = vessel->AddComponent<HEIN::FactionComponent>();
    faction->SetFactionMask(1u);
    faction->SetHostileMask(2u);
    faction->SetTargetable(true);
    if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
    {
        faction->RemoveTargetLock(possessable);
    }
    faction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f));
    if (auto* tracking = vessel->GetComponent<HEIN::TargetTrackingComponent>())
    {
        tracking->SetAutoAcquire(false);
        tracking->SetLockedOn(false);
        tracking->SetTargetID(HEIN::INVALID_ACTOR_ID);
    }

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

    // Ensure PlayerInputComponent is attached and enabled
    auto* playerInput = vessel->GetComponent<HEIN::PlayerInputComponent>();
    if (!playerInput)
    {
        playerInput = vessel->AddComponent<HEIN::PlayerInputComponent>(&actorManager);
    }
    if (playerInput)
    {
        playerInput->SetInputEnabled(true);
    }

    // Preserve archetype configuration on existing CombatBlackBoard; fallback only when unconfigured
    HEIN::CombatBlackBoard* bb = vessel->GetComponent<HEIN::CombatBlackBoard>();
    if (!bb)
    {
        bb = vessel->AddComponent<HEIN::CombatBlackBoard>();
    }
    if (bb && !bb->spellLoadout.empty())
    {
        HEIN::QuickSlotHUDComponent::EnsureGroupBar(vessel, "Spells");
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
        model->ClearOverlayAnimation(0.0f);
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

    if (auto* faction = vessel->GetComponent<HEIN::FactionComponent>())
    {
        if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
        {
            // Lock targeting using PossessableComponent's address as a unique padlock key
            faction->AddTargetLock(possessable);
        }
        else
        {
            faction->SetTargetable(false);
        }
    }

    if (auto* input = vessel->GetComponent<HEIN::PlayerInputComponent>())
    {
        input->SetInputEnabled(false);
    }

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
        bb->isSprinting = false;
        bb->isLockedOn = false;
        bb->lockedTargetID = HEIN::INVALID_ACTOR_ID;
    }

    if (auto* tracking = vessel->GetComponent<HEIN::TargetTrackingComponent>())
    {
        tracking->SetAutoAcquire(false);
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
