#include "pch.h"
#include "PossessionSystem.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/EquipmentLoadoutComponent.h"
#include "Components/PlayerInputComponent.h"
#include "Components/PossessableComponent.h"
#include "Factory/ActorFactory.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/TerrainColliderComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/GaugeComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <cfloat>

namespace HEIN
{
	void PossessionSystem::Reset()
	{
		ClearTransitionState();
		m_possessPromptID = INVALID_ACTOR_ID;
	}

	void PossessionSystem::ClearTransitionState()
	{
		m_isGhost = false;
		m_isDying = false;
		m_deathFreezeTimer = 0.0f;
		m_isDeathAnimPlaying = false;
		m_deathAnimTimer = 0.0f;
		m_targetVesselID = INVALID_ACTOR_ID;
	}

	void PossessionSystem::RefreshPossessPromptActor(ActorManager& actorManager, bool hidePrompt)
	{
		Actor* possessPromptAct = actorManager.GetActor(m_possessPromptID);
		if (!possessPromptAct)
		{
			possessPromptAct = actorManager.GetActorByName(L"PossessPrompt");
		}

		if (possessPromptAct)
		{
			m_possessPromptID = possessPromptAct->GetID();
			if (hidePrompt)
			{
				possessPromptAct->SetVisible(false);
				if (auto* ui = possessPromptAct->GetComponent<UIButtonComponent>())
				{
					ui->SetVisible(false);
				}
			}
		}
		else
		{
			m_possessPromptID = INVALID_ACTOR_ID;
		}
	}

	Actor* PossessionSystem::UpdatePossessionInput(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* player,
		bool isPlaying,
		const std::function<void(Actor*)>& onVesselPossessed
	)
	{
		m_targetVesselID = INVALID_ACTOR_ID;
		Actor* newlyPossessedVessel = nullptr;

		if (isPlaying && player != nullptr && !m_isDying)
		{
			auto* playerTrans = player->GetComponent<TransformComponent>();
			if (playerTrans != nullptr)
			{
				const DirectX::SimpleMath::Vector3 playerPos = playerTrans->GetPosition();
				float closestDistSq = FLT_MAX;
				Actor* closestVessel = nullptr;

				for (PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
				{
					if (!possessable || possessable->IsOccupied()) continue;
					Actor* actor = possessable->GetOwner();
					if (!actor || actor == player) continue;

					if (auto* trans = actor->GetComponent<TransformComponent>())
					{
						const float distSq = DirectX::SimpleMath::Vector3::DistanceSquared(playerPos, trans->GetPosition());
						const float radius = possessable->GetPossessRadius();
						if (distSq <= radius * radius && distSq < closestDistSq)
						{
							closestDistSq = distSq;
							closestVessel = actor;
						}
					}
				}

				if (closestVessel != nullptr)
				{
					m_targetVesselID = closestVessel->GetID();
					if (InputManager::WasActionPressed(gameContext, InputAction::Possess))
					{
						if (m_isGhost)
						{
							// Deactivate and hide Ghost Actor (preserve in memory so it can return if the possessed vessel dies)
							player->SetActive(false);
							player->SetVisible(false);
							actorManager.InvalidateComponentCache();
							if (auto* rb = player->GetComponent<RigidBodyComponent>())
							{
								rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
								rb->SetKinematic(true);
							}
							if (auto* bb = player->GetComponent<CombatBlackBoard>())
							{
								bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
								bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
							}
							if (auto* model = player->GetComponent<SkinnedModelComponent>())
							{
								model->SetVisible(false);
							}
						}
						else
						{
							// Swap directly from the current vessel to another nearby vessel
							ActorFactory::ReleaseVessel(player, actorManager);
						}

						ActorFactory::PossessVessel(closestVessel, actorManager, &gameContext);
						m_isGhost = false;
						m_isDying = false;
						m_deathFreezeTimer = 0.0f;
						m_targetVesselID = INVALID_ACTOR_ID;

						newlyPossessedVessel = closestVessel;
						if (onVesselPossessed)
						{
							onVesselPossessed(closestVessel);
						}
					}
				}
			}
		}

		// Update PossessPrompt UI visibility only during active gameplay simulation
		if (isPlaying)
		{
			Actor* promptActor = actorManager.GetActor(m_possessPromptID);
			if (!promptActor)
			{
				promptActor = actorManager.GetActorByName(L"PossessPrompt");
				if (promptActor)
				{
					m_possessPromptID = promptActor->GetID();
				}
			}
			if (promptActor)
			{
				const bool canPossess = (m_targetVesselID != INVALID_ACTOR_ID && !m_isDying);
				promptActor->SetVisible(canPossess);
				if (auto* ui = promptActor->GetComponent<UIButtonComponent>())
				{
					ui->SetVisible(canPossess);
				}
			}
		}

		return newlyPossessedVessel;
	}

	bool PossessionSystem::UpdatePlayerDeathTransition(
		ActorManager& actorManager,
		Actor* playerDiedActor,
		Actor* enemyActor,
		float deltaTime,
		const std::function<void(Actor*)>& onGhostActivated
	)
	{
		if (playerDiedActor != nullptr && !m_isGhost)
		{
			if (!m_isDying)
			{
				// Enter death freeze state: hold the dramatic hit frame before transitioning to corpse
				m_isDying = true;
				m_deathFreezeTimer = static_cast<float>(m_deathFreezeFrames) / 60.0f;

				playerDiedActor->TriggerHitstopFrames(m_deathFreezeFrames);
				if (auto* health = playerDiedActor->GetComponent<HealthComponent>())
				{
					if (health->IsHitFlashEnabled())
					{
						if (auto* model = playerDiedActor->GetComponent<SkinnedModelComponent>())
						{
							model->TriggerHitFlash(health->GetHitFlashColor(), health->GetHitFlashDuration());
						}
					}
				}

				if (enemyActor)
				{
					enemyActor->TriggerHitstopFrames(m_deathFreezeFrames);
				}

				return true;
			}

			if (m_deathFreezeTimer > 0.0f)
			{
				m_deathFreezeTimer -= deltaTime;
				if (m_deathFreezeTimer > 0.0f)
				{
					return true;
				}
			}

			if (!m_isDeathAnimPlaying)
			{
				m_isDeathAnimPlaying = true;
				float deathDuration = 3.9f;
				if (auto* sm = playerDiedActor->GetComponent<CombatStateMachineComponent>())
				{
					sm->ChangeState("Death", 0.15f);
					sm->ApplyPendingState();
					if (const auto* cfg = sm->GetCurrentStateConfig())
					{
						if (cfg->stateDuration > 0.1f)
						{
							deathDuration = cfg->stateDuration;
						}
					}
				}
				else if (auto* animator = playerDiedActor->GetComponent<AnimatorComponent>())
				{
					animator->SetLocomotionDriven(false);
					animator->CrossfadeAnimation("Death", 0.15f, true);
					const float dur = animator->GetAnimationDuration("Death");
					if (dur > 0.1f) deathDuration = dur;
				}
				m_deathAnimTimer = deathDuration;
				return true;
			}

			if (m_deathAnimTimer > 0.0f)
			{
				m_deathAnimTimer -= deltaTime;
				if (m_deathAnimTimer > 0.0f)
				{
					return true;
				}
			}

			// Death animation finished! Complete transition to ghost
			m_isDying = false;
			m_isDeathAnimPlaying = false;
			m_deathFreezeTimer = 0.0f;
			m_deathAnimTimer = 0.0f;

			DirectX::SimpleMath::Vector3 deathPos(0.0f, 0.0f, 0.0f);
			if (auto* transform = playerDiedActor->GetComponent<TransformComponent>())
			{
				deathPos = transform->GetPosition();
			}

			// Clamp death position to ground surface elevation
			float groundHeight = -FLT_MAX;
			bool foundGround = false;
			DirectX::SimpleMath::Vector3 terrainNormal;

			for (const auto& pair : actorManager.GetAllActors())
			{
				if (!pair.second) continue;
				if (auto* terrainCol = pair.second->GetComponent<TerrainColliderComponent>())
				{
					float th = 0.0f;
					if (terrainCol->GetHeightAtPosition(deathPos.x, deathPos.z, th, terrainNormal))
					{
						groundHeight = th;
						foundGround = true;
					}
					break;
				}
			}

			for (const auto& pair : actorManager.GetAllActors())
			{
				if (!pair.second || !pair.second->IsActive()) continue;
				pair.second->ForEachComponent<AABBColliderComponent>([&](AABBColliderComponent* aabbComp)
				{
					if (!aabbComp || aabbComp->IsTrigger() || aabbComp->IsWall()) return;
					if (!aabbComp->IsGround() && (aabbComp->GetCollisionLayer() & (CollisionLayer::Layer_Environment | CollisionLayer::Layer_Default)) == 0) return;

					const auto& aabb = aabbComp->GetWorldAABB();
					const float minX = aabb.Center.x - aabb.Extents.x;
					const float maxX = aabb.Center.x + aabb.Extents.x;
					const float minZ = aabb.Center.z - aabb.Extents.z;
					const float maxZ = aabb.Center.z + aabb.Extents.z;
					const float topY = aabb.Center.y + aabb.Extents.y;
					const float botY = aabb.Center.y - aabb.Extents.y;

					if (deathPos.x >= minX && deathPos.x <= maxX && deathPos.z >= minZ && deathPos.z <= maxZ && deathPos.y >= (botY - 5.0f))
					{
						if (!foundGround || topY > groundHeight)
						{
							groundHeight = topY;
							foundGround = true;
						}
					}
				});
			}

			if (foundGround && deathPos.y < groundHeight)
			{
				deathPos.y = groundHeight;
			}

			// Destroy dead actor model and attached child weapons
			for (ActorID childID : playerDiedActor->GetChildren())
			{
				actorManager.DestroyID(childID);
			}
			actorManager.DestroyID(playerDiedActor->GetID());

			// Find reusable dormant Ghost actor
			Actor* ghost = nullptr;
			for (const auto& pair : actorManager.GetAllActors())
			{
				Actor* candidate = pair.second.get();
				if (!candidate || candidate == playerDiedActor) continue;
				const auto* model = candidate->GetComponent<SkinnedModelComponent>();
				if ((model && model->IsGhostMode()) || candidate->GetActorType() == ActorType::Ghost)
				{
					ghost = candidate;
					break;
				}
			}

			if (ghost != nullptr && ghost != playerDiedActor)
			{
				ghost->SetActive(true);
				ghost->SetVisible(true);

				auto* ghostFaction = ghost->GetComponent<FactionComponent>();
				if (!ghostFaction) ghostFaction = ghost->AddComponent<FactionComponent>();
				ghostFaction->SetFactionMask(1u);
				ghostFaction->SetHostileMask(0u);
				ghostFaction->SetTargetable(false);

				if (auto* ghostInput = ghost->GetComponent<PlayerInputComponent>())
				{
					ghostInput->SetInputEnabled(true);
				}

				if (auto* ghostMove = ghost->GetComponent<CharacterMovementComponent>())
				{
					ghostMove->SetAutoCrossfadeLocomotion(true);
					ghostMove->SetAllowLockOnFacing(false);
				}

				if (auto* model = ghost->GetComponent<SkinnedModelComponent>())
				{
					model->SetVisible(true);
					model->SetGhostMode(true);
				}
				if (auto* animator = ghost->GetComponent<AnimatorComponent>())
				{
					if (animator->HasAnimation("Anim0"))
					{
						animator->ChangeAnimation("Anim0");
					}
					else if (animator->HasAnimation("Idle"))
					{
						animator->ChangeAnimation("Idle");
					}
				}

				const DirectX::SimpleMath::Vector3 ghostSpawnPos = deathPos + DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::SpawnVerticalOffset, 0.0f);
				if (auto* transform = ghost->GetComponent<TransformComponent>())
				{
					transform->SetPosition(ghostSpawnPos);
				}

				auto* bb = ghost->GetComponent<CombatBlackBoard>();
				if (!bb)
				{
					bb = ghost->AddComponent<CombatBlackBoard>();
				}
				if (bb)
				{
					bb->currentSpeed = 35.0f;
					bb->currentTurnSpeed = 12.0f;
					bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
					bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
				}

				if (!ghost->GetComponent<CharacterMovementComponent>())
				{
					ghost->AddComponent<CharacterMovementComponent>();
				}

				if (!ghost->GetComponent<PlayerInputComponent>())
				{
					ghost->AddComponent<PlayerInputComponent>(&actorManager);
				}

				auto* rb = ghost->GetComponent<RigidBodyComponent>();
				if (!rb)
				{
					rb = ghost->AddComponent<RigidBodyComponent>();
					rb->Initialize(GameConstants::Ghost::PhysicsMass, true, false);
				}
				if (rb)
				{
					rb->SetKinematic(false);
					rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
					rb->SetGroundHoverOffset(3.5f);
					rb->SetNeedsInitialSnap(false);
				}

				if (!ghost->GetComponent<CapsuleColliderComponent>())
				{
					auto* col = ghost->AddComponent<CapsuleColliderComponent>();
					col->Initialize(GameConstants::Ghost::ColliderRadius, GameConstants::Ghost::ColliderHeight);
					col->SetOffset(DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::ColliderVerticalOffset, 0.0f));
					col->SetTrigger(false);
					col->SetCollisionLayer(CollisionLayer::Layer_Player);
					col->SetCollisionMask(CollisionLayer::Layer_Environment | CollisionLayer::Layer_Ground | CollisionLayer::Layer_Wall);
				}

				ghost->Start();

				m_isGhost = true;

				if (auto* ghostBB = ghost->GetComponent<CombatBlackBoard>())
				{
					ghostBB->isLockedOn = false;
				}
				if (auto* ghostTracking = ghost->GetComponent<FactionComponent>())
				{
					ghostTracking->SetLockedOn(false);
					ghostTracking->SetTargetID(INVALID_ACTOR_ID);
				}

				// AI across all actors drops target (returns to idle or spawn tether)
				for (const auto& [id, actor] : actorManager.GetAllActors())
				{
					if (!actor || !actor->IsActive()) continue;
					if (auto* bt = actor->GetComponent<BehaviourTreeComponent>())
					{
						bt->SetTargetID(INVALID_ACTOR_ID);
					}
				}

				if (onGhostActivated)
				{
					onGhostActivated(ghost);
				}
			}
		}
		else if (playerDiedActor == nullptr && m_isDying)
		{
			m_isDying = false;
			m_deathFreezeTimer = 0.0f;
		}

		return false;
	}

	void PossessionSystem::SanitizeVesselsForSave(ActorManager& actorManager)
	{
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor) continue;

			if (auto* possessable = actor->GetComponent<PossessableComponent>())
			{
				possessable->SetOccupied(false);

				if (auto* health = actor->GetComponent<HealthComponent>())
				{
					health->SetCurrentHealth(health->GetMaxHealth());
					health->SetGameplayInvincible(false);
				}

				if (auto* input = actor->GetComponent<PlayerInputComponent>())
				{
					input->SetInputEnabled(false);
				}

				if (auto* bb = actor->GetComponent<CombatBlackBoard>())
				{
					bb->isBlockBroken = false;
					bb->currentStamina = bb->maxStamina;
					bb->currentMana = bb->maxMana;
					bb->ResetSpellCooldowns();
				}

				if (auto* loadout = actor->GetComponent<EquipmentLoadoutComponent>())
				{
					loadout->ResetRuntimeState();
				}
			}
			else if (actor->GetComponent<CombatBlackBoard>() != nullptr)
			{
				if (auto* health = actor->GetComponent<HealthComponent>())
				{
					health->SetCurrentHealth(health->GetMaxHealth());
				}
			}
		}
	}
}
