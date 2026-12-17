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
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/PlayerInputComponent.h"
#include "Components/PossessableComponent.h"
#include "Components/ProjectileEmitterComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Components/GameFlowStateMachineComponent.h"
#include "Components/EncounterTriggerComponent.h"
#include "Components/EquipmentLoadoutComponent.h"
#include "Components/ContextualHintComponent.h"
#include "Components/ScenePortalComponent.h"
#include "Components/SceneStateSwitcherComponent.h"
#include "Components/SlidingDoorComponent.h"
#include "Components/TitleMenuControllerComponent.h"
#include "Components/CombatModeComponent.h"
#include "Components/PossessionControllerComponent.h"
#include "Components/MatchFlowControllerComponent.h"
#include "Combat/CombatAudioHelper.h"
#include "../../External/Engine/Scene/WorldScene.h"
#include "Components/InteractableSpawnerComponent.h"
#include "Components/PhasedEncounterComponent.h"
#include "Systems/PossessionSystem.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/BehaviourTree/BTSelector.h"
#include "../../External/Engine/BehaviourTree/BTSequence.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Scene/SceneWorld.h"
#include "Systems/DamageSystem.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/MeshColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/OBBColliderComponent.h"
#include "Components/DamageDealerComponent.h"
#include "Components/FactionComponent.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "Components/HealthComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/SocketComponent.h"
#include "../../External/Engine/Components/StaticModelComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Factory/ComponentFactory.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"
#include "../../External/Engine/Assets/AssetRegistry.h"
#include <filesystem>
#include <utility>

namespace HEIN
{
HEIN::ActorID HEIN::ActorFactory::CreateStage(ActorManager& actorManager, GameContext& gameContext)
{
    // Prefer an authored StageFloor prefab when present in the Content Browser.
    const std::string stagePrefab = "Resources/Prefabs/StageFloor.prefab.json";
    std::error_code ec;
    const std::string resolvedPrefab = AssetRegistry::ResolvePath(stagePrefab);
    if (!resolvedPrefab.empty() && std::filesystem::exists(resolvedPrefab, ec))
    {
        const AssetRef prefabRef{ INVALID_ASSET_ID, stagePrefab };
        if (Actor* spawned = actorManager.InstantiatePrefab(prefabRef, gameContext))
        {
            return spawned->GetID();
        }
    }

    // STAGE ROOT
    HEIN::Actor* stageRoot = actorManager.CreateActor(L"StageRoot");
    HEIN::TransformComponent* rootTran = stageRoot->AddComponent<HEIN::TransformComponent>();
    rootTran->SetPosition(DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f));
    rootTran->SetScale(DirectX::SimpleMath::Vector3(10.0f));

    // FLOOR CHILD 
    HEIN::Actor* floorActor = actorManager.CreateActor(L"Floor");
    floorActor->AddComponent<HEIN::TransformComponent>();

    HEIN::StaticModelComponent* floorModel = floorActor->AddComponent<HEIN::StaticModelComponent>();
    floorModel->Initialize(
        gameContext,
        AssetRegistry::ResolvePathW(L"Resources/Models/stage/floor1.sdkmesh").c_str(),
        AssetRegistry::ResolvePathW(L"Resources/Models/stage").c_str()
    );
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
    ComponentFactory::RegisterLegacyCreator("PlayerBlackBoard", [](HEIN::Actor* owner, HEIN::ActorManager*) -> HEIN::IComponent*
    {
        auto* bb = owner->AddComponent<CombatBlackBoard>();
        if (bb)
        {
            bb->useStamina = true;
            bb->hasGuardCapability = true;
        }
        return bb;
    });
    ComponentFactory::RegisterLegacyCreator("BossBlackBoard", [](HEIN::Actor* owner, HEIN::ActorManager*) -> HEIN::IComponent*
    {
        auto* bb = owner->AddComponent<CombatBlackBoard>();
        if (bb)
        {
            bb->hasMultiParryStagger = true;
        }
        return bb;
    });
    ComponentFactory::RegisterComponent<PossessableComponent>("PossessableComponent");
    ComponentFactory::RegisterComponent<ProjectileEmitterComponent>("ProjectileEmitterComponent");
    ComponentFactory::RegisterComponent<ShockwaveEmitterComponent>("ShockwaveEmitterComponent");
    ComponentFactory::RegisterComponent<GameFlowStateMachineComponent>("GameFlowStateMachineComponent");
    ComponentFactory::RegisterComponent<EncounterTriggerComponent>("EncounterTriggerComponent");
    ComponentFactory::RegisterComponent<EquipmentLoadoutComponent>("EquipmentLoadoutComponent");
    // Legacy compatibility: route retired ActionSlotHUDComponent names into the engine's unified UIComponent.
    auto legacyActionSlotMigrator = [](HEIN::Actor* owner, HEIN::ActorManager* /*manager*/) -> HEIN::IComponent*
    {
        if (!owner) return nullptr;
        if (auto* existing = owner->GetComponent<HEIN::UIComponent>()) return existing;
        return owner->AddComponent<HEIN::UIComponent>();
    };
    ComponentFactory::RegisterLegacyCreator("ActionSlotHUDComponent", legacyActionSlotMigrator);
    ComponentFactory::RegisterLegacyCreator("QuickSlotHUDComponent", legacyActionSlotMigrator);
    ComponentFactory::RegisterLegacyCreator("SpellSlotHUDComponent", legacyActionSlotMigrator);
    ComponentFactory::RegisterComponent<ContextualHintComponent>("ContextualHintComponent");
    ComponentFactory::RegisterComponent<ScenePortalComponent>("ScenePortalComponent");
    ComponentFactory::RegisterComponent<SceneStateSwitcherComponent>("SceneStateSwitcherComponent");
    ComponentFactory::RegisterComponent<SlidingDoorComponent>("SlidingDoorComponent");
    ComponentFactory::RegisterComponent<TitleMenuControllerComponent>("TitleMenuControllerComponent");
    ComponentFactory::RegisterComponent<CombatModeComponent>("CombatModeComponent");
    ComponentFactory::RegisterComponent<PossessionControllerComponent>("PossessionControllerComponent");
    ComponentFactory::RegisterComponent<MatchFlowControllerComponent>("MatchFlowControllerComponent");
    ComponentFactory::RegisterComponent<HealthComponent>("HealthComponent");
    ComponentFactory::RegisterComponent<DamageDealerComponent>("DamageDealerComponent");
    ComponentFactory::RegisterComponent<FactionComponent>("FactionComponent");
    ComponentFactory::RegisterAlias("TargetTrackingComponent", "FactionComponent");

    // Wire game-layer combat hooks into generic engine delegates (keeps External/Engine 100% genre-agnostic).
    RegisterDualAudioPresets();
    WorldScene::SetCreateStageHook([](ActorManager& actorManager, GameContext& gameContext) -> ActorID
    {
        return ActorFactory::CreateStage(actorManager, gameContext);
    });
    struct ActiveVesselSaveSnapshot
    {
        ActorID actorID = INVALID_ACTOR_ID;
        bool hadInput = false;
        bool wasInputEnabled = false;
        bool hadPossessable = false;
        bool wasOccupied = false;
        bool wasRegistered = false;
    };
    static ActiveVesselSaveSnapshot s_activeVesselSaveSnapshot;
    WorldScene::SetBeforeSaveHook([](ActorManager& actorManager, GameContext& gameContext)
    {
        s_activeVesselSaveSnapshot = ActiveVesselSaveSnapshot{};
        if (Actor* activeViewer = actorManager.GetActor(gameContext.activeViewerActorID))
        {
            s_activeVesselSaveSnapshot.actorID = activeViewer->GetID();
            if (auto* input = activeViewer->GetComponent<PlayerInputComponent>())
            {
                s_activeVesselSaveSnapshot.hadInput = true;
                s_activeVesselSaveSnapshot.wasInputEnabled = input->IsInputEnabled();
            }
            if (auto* possessable = activeViewer->GetComponent<PossessableComponent>())
            {
                s_activeVesselSaveSnapshot.hadPossessable = true;
                s_activeVesselSaveSnapshot.wasOccupied = possessable->IsOccupied();
                s_activeVesselSaveSnapshot.wasRegistered = possessable->IsRegistered();
            }
        }
        PossessionSystem::SanitizeVesselsForSave(actorManager);
    });
    WorldScene::SetAfterSaveHook([](ActorManager& actorManager, GameContext&)
    {
        if (s_activeVesselSaveSnapshot.actorID != INVALID_ACTOR_ID)
        {
            if (Actor* activeViewer = actorManager.GetActor(s_activeVesselSaveSnapshot.actorID))
            {
                if (s_activeVesselSaveSnapshot.hadInput)
                {
                    if (auto* input = activeViewer->GetComponent<PlayerInputComponent>())
                    {
                        input->SetInputEnabled(s_activeVesselSaveSnapshot.wasInputEnabled);
                    }
                }
                if (s_activeVesselSaveSnapshot.hadPossessable)
                {
                    if (auto* possessable = activeViewer->GetComponent<PossessableComponent>())
                    {
                        possessable->SetOccupied(s_activeVesselSaveSnapshot.wasOccupied);
                        possessable->SetRegistered(s_activeVesselSaveSnapshot.wasRegistered);
                    }
                }
            }
        }
        s_activeVesselSaveSnapshot = ActiveVesselSaveSnapshot{};
    });
    SceneWorld::SetGlobalTriggerHandler([](const TriggerEventPayLoad& payLoad, ActorManager& actorManager)
    {
        DamageSystem::GetInstance().HandlTriggerHit(payLoad, actorManager);
    });
    ColliderComponent::SetDebugStateResolver([](Actor* owner, ColliderDebugVisualState& outState) -> bool
    {
        if (!owner) return false;
        if (const auto* dealer = owner->GetComponent<DamageDealerComponent>())
        {
            if (!dealer->IsActive())
            {
                outState = ColliderDebugVisualState::Disabled;
                return true;
            }
        }
        if (const auto* health = owner->GetComponent<HealthComponent>())
        {
            if (health->IsInvincible())
            {
                outState = ColliderDebugVisualState::Invincible;
                return true;
            }
        }
        return false;
    });
    ParticleComponent::SetTrailEmitQuery([](Actor* owner) -> bool
    {
        if (!owner) return false;
        if (const auto* dealer = owner->GetComponent<DamageDealerComponent>())
        {
            return dealer->IsActive();
        }
        return false;
    });
    LockOnTargetProvider lockOnProvider;
    lockOnProvider.resolveAnchorOffset = [](Actor* actor, const DirectX::SimpleMath::Vector3& defaultOffset) -> DirectX::SimpleMath::Vector3
    {
        if (actor)
        {
            if (const auto* faction = actor->GetComponent<FactionComponent>())
            {
                return faction->GetLockOnOffset();
            }
        }
        return defaultOffset;
    };
    lockOnProvider.isValidTarget = [](Actor* ownerActor, Actor* candidate) -> bool
    {
        if (!candidate || !candidate->IsActive() || candidate == ownerActor) return false;
        if (const auto* health = candidate->GetComponent<HealthComponent>())
        {
            if (health->isDead()) return false;
        }
        const auto* candFaction = candidate->GetComponent<FactionComponent>();
        if (candFaction && !candFaction->IsTargetable()) return false;
        if (ownerActor)
        {
            if (const auto* ownerFaction = ownerActor->GetComponent<FactionComponent>())
            {
                return ownerFaction->IsHostileTo(candFaction);
            }
        }
        return candidate->GetComponent<HealthComponent>() != nullptr;
    };
    lockOnProvider.forEachCandidate = [](ActorManager* manager, Actor* ownerActor, const std::function<void(Actor*)>& visitor)
    {
        if (!manager || !visitor) return;
        if (ownerActor && ownerActor->GetComponent<FactionComponent>())
        {
            for (FactionComponent* candFaction : manager->GetActiveComponents<FactionComponent>())
            {
                if (candFaction && candFaction->GetOwner()) visitor(candFaction->GetOwner());
            }
            return;
        }
        for (const auto& [id, actorPtr] : manager->GetAllActors())
        {
            if (actorPtr) visitor(actorPtr.get());
        }
    };
    lockOnProvider.canOwnerLockOn = [](Actor* ownerActor) -> bool
    {
        if (!ownerActor || !ownerActor->IsActive()) return false;
        if (const auto* ownerFaction = ownerActor->GetComponent<FactionComponent>())
        {
            if (!ownerFaction->IsTargetable() && ownerFaction->GetHostileMask() == 0u) return false;
        }
        return true;
    };
    lockOnProvider.syncOwnerLockState = [](Actor* ownerActor, bool locked, ActorID targetID, bool updateTargetID)
    {
        if (!ownerActor) return;
        if (auto* tracking = ownerActor->GetComponent<FactionComponent>())
        {
            tracking->SetLockedOn(locked);
            if (updateTargetID) tracking->SetTargetID(targetID);
        }
    };
    LockOnCameraMode::SetTargetProvider(std::move(lockOnProvider));
    ComponentFactory::RegisterComponent<InteractableSpawnerComponent>("InteractableSpawnerComponent");
    ComponentFactory::RegisterComponent<PhasedEncounterComponent>("PhasedEncounterComponent");

    BehaviourTreeComponent::SetDefaultInitializer(&ActorFactory::SetupEnemyAI);

    // Configure project-specific faction channel labels for the editor inspector
    FactionComponent::SetChannelName(0, "Player / Ally");
    FactionComponent::SetChannelName(1, "Enemy / Boss");
    FactionComponent::SetChannelName(2, "Faction C / Rival");
    FactionComponent::SetChannelName(3, "Neutral / Prop");

    // Register zero-dependency data bindings for unified UIComponent gauges.
    UIBindingRegistry::RegisterRangeProvider("Health", [](Actor* target, float& outCurrent, float& outMax) -> bool
    {
        if (!target) return false;
        if (const auto* health = target->GetComponent<HealthComponent>())
        {
            outCurrent = std::max(0.0f, health->GetCurrentHealth());
            outMax = std::max(1.0f, health->GetMaxHealth());
            return true;
        }
        return false;
    });
    UIBindingRegistry::RegisterRangeProvider("Stamina", [](Actor* target, float& outCurrent, float& outMax) -> bool
    {
        if (!target) return false;
        if (const auto* bb = target->GetComponent<CombatBlackBoard>())
        {
            outCurrent = std::max(0.0f, bb->currentStamina);
            outMax = std::max(1.0f, bb->maxStamina);
            return true;
        }
        return false;
    });
    UIBindingRegistry::RegisterRangeProvider("Mana", [](Actor* target, float& outCurrent, float& outMax) -> bool
    {
        if (!target) return false;
        if (const auto* bb = target->GetComponent<CombatBlackBoard>())
        {
            outCurrent = std::max(0.0f, bb->currentMana);
            outMax = std::max(1.0f, bb->maxMana);
            return true;
        }
        return false;
    });

    // Register zero-dependency action slot bindings so UIComponent IconSlots can pull any actor's loadout data directly.
    auto populateSlotFromEntry = [](const Actor* target, const LoadoutEntry& entry, float alertTimer, bool isSelected, UISlotBindingState& outState)
    {
        outState.hasEntry = true;
        outState.iconTexPath = entry.iconTexPath;
        outState.statusLabel = entry.displayName;
        outState.keyHint = entry.keybindLabel;
        outState.accentColor = entry.accentColor;
        outState.overrideAccentColor = true;
        outState.cooldownRemaining = std::max(0.0f, entry.cooldownRemaining);
        outState.cooldownMax = std::max(0.05f, entry.cooldownDuration);
        outState.isActive = isSelected;
        outState.isAlerting = (alertTimer > 0.001f);

        bool enoughMana = true;
        if (entry.manaCost > 0.001f && target != nullptr)
        {
            if (const auto* bb = target->GetComponent<CombatBlackBoard>())
            {
                if (bb->useMana && bb->currentMana < entry.manaCost)
                {
                    enoughMana = false;
                }
            }
        }
        outState.isReady = (outState.cooldownRemaining <= 0.01f) && enoughMana;
        outState.isDanger = outState.isAlerting && !enoughMana;
    };

    UIBindingRegistry::RegisterSlotProvider("Loadout.Active", [populateSlotFromEntry](Actor* target, const std::string& channelArg, UISlotBindingState& outState) -> bool
    {
        if (!target) return false;
        const auto* loadout = target->GetComponent<EquipmentLoadoutComponent>();
        if (!loadout) return false;

        const LoadoutChannel* ch = nullptr;
        if (!channelArg.empty())
        {
            ch = loadout->FindChannel(channelArg);
        }
        else if (!loadout->GetChannels().empty())
        {
            ch = &loadout->GetChannels().front();
        }
        if (!ch || ch->entries.empty() || ch->activeIndex < 0 || ch->activeIndex >= static_cast<int>(ch->entries.size()))
        {
            outState.hasEntry = false;
            return true;
        }

        populateSlotFromEntry(target, ch->entries[ch->activeIndex], loadout->GetAlertFlashTimer(ch->key), false, outState);
        return true;
    });

    UIBindingRegistry::RegisterSlotProvider("Loadout.Index", [populateSlotFromEntry](Actor* target, const std::string& arg, UISlotBindingState& outState) -> bool
    {
        if (!target) return false;
        const auto* loadout = target->GetComponent<EquipmentLoadoutComponent>();
        if (!loadout) return false;

        std::string channelKey;
        int slotIdx = 0;
        const size_t colonPos = arg.find(':');
        if (colonPos != std::string::npos)
        {
            channelKey = arg.substr(0, colonPos);
            try { slotIdx = std::stoi(arg.substr(colonPos + 1)); }
            catch (...) { slotIdx = 0; }
        }
        else if (!arg.empty())
        {
            try { slotIdx = std::stoi(arg); }
            catch (...) { channelKey = arg; slotIdx = 0; }
        }

        const LoadoutChannel* ch = nullptr;
        if (!channelKey.empty())
        {
            ch = loadout->FindChannel(channelKey);
        }
        else if (!loadout->GetChannels().empty())
        {
            ch = &loadout->GetChannels().front();
        }
        if (!ch || slotIdx < 0 || slotIdx >= static_cast<int>(ch->entries.size()))
        {
            outState.hasEntry = false;
            return true;
        }

        const bool isSelected = (ch->activeIndex == slotIdx);
        populateSlotFromEntry(target, ch->entries[slotIdx], isSelected ? loadout->GetAlertFlashTimer(ch->key) : 0.0f, isSelected, outState);
        return true;
    });

    UIBindingRegistry::RegisterSlotProvider("Ability.SoulSling", [](Actor* /*target*/, const std::string& /*arg*/, UISlotBindingState& outState) -> bool
    {
        outState = PossessionSystem::GetPublishedAbilityHudState();
        return true;
    });

    // Register Stamina, Mana, Dodge, and Block data bindings on the engine's generic UIBindingRegistry.
    auto staminaOrManaProvider = [](Actor* target, float& outCurrent, float& outMax) -> bool
    {
        if (!target) return false;
        auto* bb = target->GetComponent<CombatBlackBoard>();
        if (!bb) return false;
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
    };
    UIBindingRegistry::RegisterRangeProvider("Stamina", staminaOrManaProvider);
    UIBindingRegistry::RegisterRangeProvider("Block", staminaOrManaProvider);
    UIBindingRegistry::RegisterRangeProvider("Dodge", staminaOrManaProvider);
    UIBindingRegistry::RegisterRangeProvider("Mana", [](Actor* target, float& outCurrent, float& outMax) -> bool
    {
        if (!target) return false;
        auto* bb = target->GetComponent<CombatBlackBoard>();
        if (!bb) return false;
        outCurrent = std::max(0.0f, bb->currentMana);
        outMax = bb->maxMana;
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

    auto* faction = enemyActor->GetComponent<HEIN::FactionComponent>();
    if (!faction)
    {
        faction = enemyActor->AddComponent<HEIN::FactionComponent>(actorManager);
        faction->SetFactionMask(2u);
        faction->SetHostileMask(1u);
        faction->SetTargetable(true);
        faction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f));
    }
    faction->SetAutoAcquire(true);
    if (auto* animator = enemyActor->GetComponent<HEIN::AnimatorComponent>())
    {
        animator->EnsureDefaultFootIKChains();
        animator->SetIKEnabled(true);
    }

    HEIN::BehaviourTreeComponent* btComp = enemyActor->GetComponent<HEIN::BehaviourTreeComponent>();
    if (!btComp)
    {
        btComp = enemyActor->AddComponent<HEIN::BehaviourTreeComponent>();
    }
    const EnemyAIProfile aiProfile = btComp->GetAIProfile();

    std::unique_ptr<HEIN::BTSelector> aiBrain = std::make_unique<HEIN::BTSelector>();

    // Leashing sequence keeps any enemy or sparring partner tethered inside its configured aggro radius.
    std::unique_ptr<HEIN::BTSequence> leashSequence = std::make_unique<HEIN::BTSequence>();
    leashSequence->AddChild(std::make_unique<HEIN::BTCheckTetherNode>(btComp->m_aggroRange));
    leashSequence->AddChild(std::make_unique<HEIN::BTReturnToSpawnNode>(28.0f));
    aiBrain->AddChild(std::move(leashSequence));

    if (aiProfile == EnemyAIProfile::BeginnerDummy)
    {
        // Slow, heavily telegraphed beginner sparring opponent with wide recovery pauses so new players read timings easily.
        std::unique_ptr<HEIN::BTSequence> dummySwing = std::make_unique<HEIN::BTSequence>();
        dummySwing->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, maxAtkRange));
        dummySwing->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
        dummySwing->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(2.85f, std::make_unique<HEIN::BTAttackNode>(1.85f, maxAtkRange, false, 2.65f)));
        aiBrain->AddChild(std::move(dummySwing));

        std::unique_ptr<HEIN::BTSequence> dummyStrafe = std::make_unique<HEIN::BTSequence>();
        dummyStrafe->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, preferredRange + 10.0f));
        dummyStrafe->AddChild(std::make_unique<HEIN::BTStrafeNode>(16.0f, preferredRange + 2.0f, 1.35f, true));
        aiBrain->AddChild(std::move(dummyStrafe));

        aiBrain->AddChild(std::make_unique<HEIN::BTChaseNode>(preferredRange + 4.0f, 30.0f, true));
        aiBrain->AddChild(std::make_unique<HEIN::BTIdleNode>());
        btComp->Initialize(std::move(aiBrain), actorManager, targetID);
        return;
    }

    if (aiProfile == EnemyAIProfile::TelegraphedSparring)
    {
        // Rhythmic, telegraphed swings with generous recovery gaps for practicing Block, Perfect Parry, and Guard Counter.
        std::unique_ptr<HEIN::BTSequence> sparSwing = std::make_unique<HEIN::BTSequence>();
        sparSwing->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, maxAtkRange));
        sparSwing->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
        sparSwing->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(2.15f, std::make_unique<HEIN::BTAttackNode>(1.7f, maxAtkRange, false, 2.05f)));
        aiBrain->AddChild(std::move(sparSwing));

        std::unique_ptr<HEIN::BTSequence> sparStrafe = std::make_unique<HEIN::BTSequence>();
        sparStrafe->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, preferredRange + 8.0f));
        sparStrafe->AddChild(std::make_unique<HEIN::BTStrafeNode>(21.0f, preferredRange, 1.10f, true));
        aiBrain->AddChild(std::move(sparStrafe));

        aiBrain->AddChild(std::make_unique<HEIN::BTChaseNode>(preferredRange, 38.0f, true));
        aiBrain->AddChild(std::make_unique<HEIN::BTIdleNode>());
        btComp->Initialize(std::move(aiBrain), actorManager, targetID);
        return;
    }

    if (aiProfile == EnemyAIProfile::ThreatLaneSentry)
    {
        // Bounded lane guardian that steps and swings steadily to create clear Red-Tether and Near-Miss opportunities.
        std::unique_ptr<HEIN::BTSequence> laneSwing = std::make_unique<HEIN::BTSequence>();
        laneSwing->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, maxAtkRange * 1.15f));
        laneSwing->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
        laneSwing->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(1.80f, std::make_unique<HEIN::BTAttackNode>(1.75f, maxAtkRange * 1.15f, false, 1.65f)));
        aiBrain->AddChild(std::move(laneSwing));

        std::unique_ptr<HEIN::BTSequence> laneStrafe = std::make_unique<HEIN::BTSequence>();
        laneStrafe->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, strafeRange));
        laneStrafe->AddChild(std::make_unique<HEIN::BTStrafeNode>(28.0f, preferredRange, 1.25f, true));
        aiBrain->AddChild(std::move(laneStrafe));

        aiBrain->AddChild(std::make_unique<HEIN::BTChaseNode>(preferredRange, 44.0f, true));
        aiBrain->AddChild(std::make_unique<HEIN::BTIdleNode>());
        btComp->Initialize(std::move(aiBrain), actorManager, targetID);
        return;
    }

    // ---------------------------------------------------------
    // Enraged Berserker (Health <= 50%)
    // ---------------------------------------------------------
    std::unique_ptr<HEIN::BTSequence> phase2Branch = std::make_unique<HEIN::BTSequence>();
    phase2Branch->AddChild(std::make_unique<HEIN::BTCheckHealth>(0.0f, GameConstants::BossAI::Phase2HealthThreshold));

    std::unique_ptr<HEIN::BTSelector> phase2Combat = std::make_unique<HEIN::BTSelector>();

    // Phase 2 occasional disengage dodge gated on pacing cooldown so it never input-reads frame 1 of player swings
    std::unique_ptr<HEIN::BTSequence> reactiveDodge = std::make_unique<HEIN::BTSequence>();
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCheckDistance>(0.0f, 18.0f));
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCheckTargetStance>(true));
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCheckActionCooldown>());
    reactiveDodge->AddChild(std::make_unique<HEIN::BTCooldownDecorator>(GameConstants::BossAI::ReactiveDodgeCooldown, std::make_unique<HEIN::BTDodgeNode>(GameConstants::BossAI::DodgeActionDuration)));
    phase2Combat->AddChild(std::move(reactiveDodge));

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
    faction->SetAutoAcquire(false);
    faction->SetLockedOn(false);
    faction->SetTargetID(HEIN::INVALID_ACTOR_ID);

    // Preserve natural facing yaw on entry (PossessionSystem aligns toward locked-on hostile when active).
    if (auto* transform = vessel->GetComponent<HEIN::TransformComponent>())
    {
        const DirectX::SimpleMath::Vector3 euler = transform->GetRotationEuler();
        transform->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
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

    // Enable integrated procedural foot IK on possessed vessel
    if (auto* animator = vessel->GetComponent<HEIN::AnimatorComponent>())
    {
        animator->EnsureDefaultFootIKChains();
        animator->SetIKEnabled(true);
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
    if (auto* loadout = vessel->GetComponent<HEIN::EquipmentLoadoutComponent>())
    {
        loadout->SyncEquippedVisuals(true);
    }
    if (auto* uiComp = vessel->GetComponent<HEIN::UIComponent>())
    {
        if (uiComp->GetHudVisibilityMode() == HEIN::HudVisibilityMode::ActiveViewerOnly)
        {
            uiComp->SetVisible(true);
        }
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
        bb->isSprintExhausted = false;
        bb->currentStamina = bb->maxStamina;
        bb->currentMana = bb->maxMana;

        if (bb->useMana && !vessel->GetComponent<HEIN::ProjectileEmitterComponent>())
        {
            vessel->AddComponent<HEIN::ProjectileEmitterComponent>(&actorManager);
        }
    }
    auto* cm = vessel->GetComponent<HEIN::CharacterMovementComponent>();
    if (!cm)
    {
        cm = vessel->AddComponent<HEIN::CharacterMovementComponent>();
    }
    if (cm)
    {
        cm->SetMovementEnabled(true);
    }
    if (auto* sm = vessel->GetComponent<HEIN::CombatStateMachineComponent>())
    {
        sm->SetSimulationEnabled(true);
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
            vesselSound->ApplyPreset("CombatCharacter");
        }
    }

    if (auto* rb = vessel->GetComponent<HEIN::RigidBodyComponent>())
    {
        rb->SetKinematic(false);
        rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
    }

    // Switch to Idle animation
    if (auto* animator = vessel->GetComponent<HEIN::AnimatorComponent>())
    {
        animator->ClearOverlayAnimation(0.0f);
        animator->ChangeAnimation("Idle");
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
    actorManager.InvalidateComponentCache();
}

void HEIN::ActorFactory::ReleaseVessel(
    Actor* vessel,
    ActorManager& actorManager,
    bool allowFinishActiveAction
)
{
    if (!vessel) return;

    if (auto* input = vessel->GetComponent<HEIN::PlayerInputComponent>())
    {
        input->SetInputEnabled(false);
    }

    if (auto* uiComp = vessel->GetComponent<HEIN::UIComponent>())
    {
        if (uiComp->GetHudVisibilityMode() == HEIN::HudVisibilityMode::ActiveViewerOnly)
        {
            uiComp->SetVisible(false);
        }
    }

    if (auto* bb = vessel->GetComponent<HEIN::CombatBlackBoard>())
    {
        bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->lookIntent = DirectX::SimpleMath::Vector3::Zero;
        bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
        bb->isJumping = false;
        bb->isSprinting = false;
    }

    if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
    {
        possessable->SetOccupied(false);
    }

    auto* sm = vessel->GetComponent<HEIN::CombatStateMachineComponent>();
    const bool keepActionLingering = allowFinishActiveAction && sm != nullptr && sm->IsAttacking();
    if (keepActionLingering)
    {
        // Let the vacated vessel finish its active attack/spell while briefly holding aggro as a bait shell.
        if (auto* health = vessel->GetComponent<HEIN::HealthComponent>())
        {
            health->SetGameplayInvincible(true);
        }
        if (auto* cm = vessel->GetComponent<HEIN::CharacterMovementComponent>())
        {
            cm->ClearImpulse();
            cm->SetMovementEnabled(false);
        }
        if (auto* rb = vessel->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
            rb->SetKinematic(true);
        }
        actorManager.InvalidateComponentCache();
        return;
    }

    SettleReleasedVesselDormant(vessel, actorManager);
}

void HEIN::ActorFactory::SettleReleasedVesselDormant(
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
        faction->SetAutoAcquire(false);
        faction->SetLockedOn(false);
        faction->SetTargetID(HEIN::INVALID_ACTOR_ID);
    }

    if (auto* health = vessel->GetComponent<HEIN::HealthComponent>())
    {
        health->SetGameplayInvincible(true);
    }

    if (auto* animator = vessel->GetComponent<HEIN::AnimatorComponent>())
    {
        animator->SetIKEnabled(false);
    }

    if (auto* bb = vessel->GetComponent<HEIN::CombatBlackBoard>())
    {
        bb->isAttacking = false;
    }

    if (auto* rb = vessel->GetComponent<HEIN::RigidBodyComponent>())
    {
        rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        rb->SetKinematic(true);
    }

    if (auto* cm = vessel->GetComponent<HEIN::CharacterMovementComponent>())
    {
        cm->ClearImpulse();
        cm->SetMovementEnabled(false);
    }

    if (auto* sm = vessel->GetComponent<HEIN::CombatStateMachineComponent>())
    {
        sm->ChangeState("Idle", 0.1f);
        sm->ApplyPendingState();
        sm->SetSimulationEnabled(false);
    }

    if (auto* possessable = vessel->GetComponent<HEIN::PossessableComponent>())
    {
        possessable->ApplyDormantAnimation(0.15f);
    }
    else if (auto* animator = vessel->GetComponent<HEIN::AnimatorComponent>())
    {
        animator->ChangeAnimation("Idle");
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

    actorManager.InvalidateComponentCache();
}
} // namespace HEIN
