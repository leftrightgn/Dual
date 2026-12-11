#include "pch.h"
#include "PossessionSystem.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/EquipmentLoadoutComponent.h"
#include "Components/PlayerInputComponent.h"
#include "Components/PossessableComponent.h"
#include "Factory/ActorFactory.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/TerrainColliderComponent.h"
#include "../../External/Engine/Components/DamageDealerComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/GaugeComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/Message/Messenger.h"
#include "../../External/Engine/System/PostProcessSystem.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace HEIN
{
	static float ComputePointToSegmentDistance(
		const DirectX::SimpleMath::Vector3& p,
		const DirectX::SimpleMath::Vector3& a,
		const DirectX::SimpleMath::Vector3& b
	)
	{
		// Project point P onto line segment AB to measure how close a hostile sits to the Soul's flight path.
		const DirectX::SimpleMath::Vector3 ab = b - a;
		const float lenSq = ab.LengthSquared();
		const float t = (lenSq > 1e-4f) ? std::clamp((p - a).Dot(ab) / lenSq, 0.0f, 1.0f) : 0.0f;
		const DirectX::SimpleMath::Vector3 closest = a + ab * t;
		return DirectX::SimpleMath::Vector3::Distance(p, closest);
	}

	static DirectX::SimpleMath::Vector3 GetActorTetherAnchorPos(const Actor* actor, const TransformComponent* trans)
	{
		DirectX::SimpleMath::Vector3 offset(0.0f, 8.0f, 0.0f);
		if (actor)
		{
			if (const auto* possessable = actor->GetComponent<PossessableComponent>())
			{
				offset = possessable->GetTetherOffset();
			}
		}
		return trans ? (trans->GetPosition() + offset) : offset;
	}

	static bool IsVesselAliveAndAvailable(Actor* actor)
	{
		if (!actor || !actor->IsActive()) return false;
		if (const auto* health = actor->GetComponent<HealthComponent>())
		{
			if (health->isDead()) return false;
		}
		return true;
	}

	// Resolve the Ghost's authored flight clip ("SoulFlight" -> "Jump_Fwd" -> "Jump") without hardcoding asset paths.
	static ClipHandle ResolveSoulFlightClip(const AnimatorComponent* animator, bool& outIsDedicatedFlightClip)
	{
		outIsDedicatedFlightClip = false;
		if (!animator) return ClipHandle{};
		if (ClipHandle h = animator->GetClipHandle("SoulFlight"); h.IsValid())
		{
			outIsDedicatedFlightClip = true;
			return h;
		}
		if (ClipHandle h = animator->GetClipHandle("Jump_Fwd"); h.IsValid()) return h;
		return animator->GetClipHandle("Jump");
	}

	// Orient any flying Soul along its travel direction (adds synthetic pitch lean only when falling back to Jump_Fwd).
	static void ApplySoulFlightTransform(
		TransformComponent* trans,
		const DirectX::SimpleMath::Vector3& pos,
		const DirectX::SimpleMath::Vector3& dir,
		float flightProgress01,
		bool addSyntheticForwardLean)
	{
		if (!trans) return;
		trans->SetPosition(pos);
		const float yaw = std::atan2(dir.x, dir.z) + DirectX::XM_PI;
		const float pitch = addSyntheticForwardLean
			? -(0.36f + 0.18f * std::sin(flightProgress01 * DirectX::XM_PI))
			: 0.0f;
		trans->SetRotationEuler(DirectX::SimpleMath::Vector3(pitch, yaw, 0.0f));
	}

	// Drive the Soul's flight animation: plays dedicated "SoulFlight" clip smoothly, or holds the mid-air apex of Jump_Fwd.
	static void DriveSoulFlightPose(AnimatorComponent* animator, float flightProgress01, bool isInitialLaunch)
	{
		if (!animator) return;
		bool isDedicated = false;
		const ClipHandle clip = ResolveSoulFlightClip(animator, isDedicated);
		if (!clip.IsValid()) return;

		animator->SetLocomotionDriven(false);
		if (isDedicated)
		{
			if (isInitialLaunch)
			{
				PoseSourceCommand cmd;
				cmd.clip = clip;
				cmd.looping = true;
				cmd.hasCommand = true;
				cmd.forceRestart = true;
				cmd.blendDuration = 0.08f;
				cmd.seekTime = -1.0f;
				animator->ApplyPoseSourceCommand(cmd);
			}
			return;
		}

		const float duration = animator->GetClipDuration(clip);
		if (duration <= 0.001f) return;
		PoseSourceCommand cmd;
		cmd.clip = clip;
		cmd.looping = false;
		cmd.hasCommand = true;
		cmd.forceRestart = isInitialLaunch;
		cmd.blendDuration = isInitialLaunch ? 0.08f : 0.0f;
		const float apexFraction = 0.25f + 0.30f * std::clamp(flightProgress01, 0.0f, 1.0f);
		cmd.seekTime = duration * apexFraction;
		animator->ApplyPoseSourceCommand(cmd);
	}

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
		m_phase = SlingshotPhase::None;
		m_worldTimeScale = 1.0f;
		m_aimElapsed = 0.0f;
		m_swapCooldownTimer = 0.0f;
		m_sourceVesselID = INVALID_ACTOR_ID;
		m_flightTargetVesselID = INVALID_ACTOR_ID;
		m_flightSoulActorID = INVALID_ACTOR_ID;
		m_visualState.soulActorID = INVALID_ACTOR_ID;
		m_savedLockOnTargetID = INVALID_ACTOR_ID;
		m_wasLockedOnBeforeSwap = false;
		m_flightElapsed = 0.0f;
		m_minHostileDistInFlight = FLT_MAX;
		m_interceptHoldTimer = 0.0f;
		m_gameOverDispatched = false;
		m_lingeringVesselID = INVALID_ACTOR_ID;
		m_lingeringTimer = 0.0f;
		m_visualState = SlingshotVisualState{};
	}

	void PossessionSystem::SetPhase(SlingshotPhase nextPhase, const PossessionCallbacks& callbacks)
	{
		if (m_phase == nextPhase) return;
		m_phase = nextPhase;
		m_visualState.phase = nextPhase;
		if (callbacks.onSlingshotPhaseChanged)
		{
			callbacks.onSlingshotPhaseChanged(nextPhase);
		}
	}

	void PossessionSystem::RegisterVessel(Actor* vessel)
	{
		if (!vessel) return;
		if (auto* possessable = vessel->GetComponent<PossessableComponent>())
		{
			possessable->SetRegistered(true);
		}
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

	void PossessionSystem::UpdateTimeScale(float rawDt)
	{
		float targetScale = 1.0f;
		float smoothSpeed = 12.0f;
		if (m_phase == SlingshotPhase::Aiming)
		{
			targetScale = m_aimTimeScale;
			smoothSpeed = 24.0f;
		}
		else if (m_phase == SlingshotPhase::InFlight)
		{
			targetScale = m_flightTimeScale;
			smoothSpeed = 20.0f;
		}
		else if (m_phase == SlingshotPhase::Intercepted)
		{
			targetScale = m_interceptTimeScale;
			smoothSpeed = 30.0f;
		}
		const float alpha = 1.0f - std::exp(-smoothSpeed * std::clamp(rawDt, 0.0001f, 0.05f));
		m_worldTimeScale = std::lerp(m_worldTimeScale, targetScale, alpha);
		if (std::abs(m_worldTimeScale - targetScale) < 0.005f)
		{
			m_worldTimeScale = targetScale;
		}
		m_visualState.worldTimeScale = m_worldTimeScale;
	}

	void PossessionSystem::UpdateLingeringVessel(ActorManager& actorManager, float worldDt, Actor* activePlayer)
	{
		if (m_lingeringVesselID == INVALID_ACTOR_ID) return;
		Actor* lingering = actorManager.GetActor(m_lingeringVesselID);
		if (!lingering)
		{
			m_lingeringVesselID = INVALID_ACTOR_ID;
			m_lingeringTimer = 0.0f;
			return;
		}

		m_lingeringTimer -= worldDt;
		auto* sm = lingering->GetComponent<CombatStateMachineComponent>();
		const bool finishedAction = (!sm || !sm->IsAttacking());
		if (m_lingeringTimer <= 0.0f || finishedAction)
		{
			ActorFactory::SettleReleasedVesselDormant(lingering, actorManager);
			m_lingeringVesselID = INVALID_ACTOR_ID;
			m_lingeringTimer = 0.0f;

			// Once the vacated shell finishes its lingering bait window, shift hostile AI onto the new vessel.
			if (activePlayer != nullptr && m_phase == SlingshotPhase::None)
			{
				for (BehaviourTreeComponent* bt : actorManager.GetActiveComponents<BehaviourTreeComponent>())
				{
					if (bt)
					{
						bt->SetTargetID(activePlayer->GetID());
					}
				}
			}
		}
	}

	Actor* PossessionSystem::FindNearbyUnregisteredOrDormantVessel(ActorManager& actorManager, Actor* player, bool unregisteredOnly) const
	{
		if (!player) return nullptr;
		auto* playerTrans = player->GetComponent<TransformComponent>();
		if (!playerTrans) return nullptr;

		const DirectX::SimpleMath::Vector3 playerPos = playerTrans->GetPosition();
		float closestDistSq = FLT_MAX;
		Actor* closestVessel = nullptr;

		for (PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
		{
			if (!possessable || possessable->IsOccupied()) continue;
			if (unregisteredOnly && possessable->IsRegistered()) continue;
			Actor* actor = possessable->GetOwner();
			if (!actor || actor == player || !IsVesselAliveAndAvailable(actor)) continue;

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
		return closestVessel;
	}

	// Check whether target vessel is within the active or target vessel's configured slingshot range
	static bool IsWithinSlingshotRange(Actor* source, Actor* target)
	{
		if (!source || !target) return false;
		const auto* srcPossess = source->GetComponent<PossessableComponent>();
		const auto* dstPossess = target->GetComponent<PossessableComponent>();
		float maxRange = (srcPossess && srcPossess->GetSlingshotRange() > 0.0f)
			? srcPossess->GetSlingshotRange()
			: (dstPossess ? dstPossess->GetSlingshotRange() : 0.0f);
		if (maxRange <= 0.0f) return true;

		const auto* srcTrans = source->GetComponent<TransformComponent>();
		const auto* dstTrans = target->GetComponent<TransformComponent>();
		if (!srcTrans || !dstTrans) return false;

		const DirectX::SimpleMath::Vector3 delta = dstTrans->GetPosition() - srcTrans->GetPosition();
		return delta.LengthSquared() <= (maxRange * maxRange);
	}

	Actor* PossessionSystem::PickRegisteredTargetVessel(GameContext& gameContext, ActorManager& actorManager, Actor* player) const
	{
		if (!player) return nullptr;
		auto* playerTrans = player->GetComponent<TransformComponent>();
		if (!playerTrans) return nullptr;

		std::vector<Actor*> candidates;
		for (PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
		{
			if (!possessable || possessable->IsOccupied() || !possessable->IsRegistered()) continue;
			Actor* actor = possessable->GetOwner();
			if (!actor || actor == player || !IsVesselAliveAndAvailable(actor)) continue;
			if (!IsWithinSlingshotRange(player, actor)) continue;
			candidates.push_back(actor);
		}
		if (candidates.empty()) return nullptr;
		if (candidates.size() == 1) return candidates[0];

		// When 3+ vessels are registered, snap to the registered vessel closest to the camera's forward aim ray.
		DirectX::SimpleMath::Vector3 camPos = playerTrans->GetPosition();
		DirectX::SimpleMath::Vector3 camFwd = playerTrans->GetForward();
		if (gameContext.mainCamera != nullptr)
		{
			camPos = gameContext.mainCamera->GetPosition();
			DirectX::SimpleMath::Matrix invView = gameContext.mainCamera->GetView().Invert();
			camFwd = invView.Forward();
		}
		if (camFwd.LengthSquared() > 1e-4f) camFwd.Normalize();

		Actor* bestTarget = candidates[0];
		float bestScore = -FLT_MAX;
		for (Actor* candidate : candidates)
		{
			auto* trans = candidate->GetComponent<TransformComponent>();
			if (!trans) continue;
			DirectX::SimpleMath::Vector3 toCand = trans->GetPosition() - camPos;
			const float dist = toCand.Length();
			if (dist < 1e-3f) continue;
			toCand /= dist;
			const float alignment = camFwd.Dot(toCand);
			if (alignment > bestScore)
			{
				bestScore = alignment;
				bestTarget = candidate;
			}
		}
		return bestTarget;
	}

	bool PossessionSystem::HasRegisteredTargetVessel(ActorManager& actorManager, Actor* currentActor) const
	{
		for (PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
		{
			if (!possessable || possessable->IsOccupied() || !possessable->IsRegistered()) continue;
			Actor* actor = possessable->GetOwner();
			if (!actor || actor == currentActor || !IsVesselAliveAndAvailable(actor)) continue;
			if (currentActor && !IsWithinSlingshotRange(currentActor, actor)) continue;
			return true;
		}
		return false;
	}

	bool PossessionSystem::HasAnyOtherAvailableVessel(ActorManager& actorManager, Actor* excludeActor) const
	{
		for (PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
		{
			if (!possessable || possessable->IsOccupied()) continue;
			Actor* actor = possessable->GetOwner();
			if (!actor || actor == excludeActor || !IsVesselAliveAndAvailable(actor)) continue;
			return true;
		}
		return false;
	}

	Actor* PossessionSystem::FindReusableGhostActor(ActorManager& actorManager, Actor* excludeActor) const
	{
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* candidate = pair.second.get();
			if (!candidate || candidate == excludeActor) continue;
			if (candidate->GetActorType() == ActorType::Ghost)
			{
				return candidate;
			}
			const auto* candidateFaction = candidate->GetComponent<FactionComponent>();
			if (candidateFaction && !candidateFaction->IsTargetable() && candidateFaction->GetHostileMask() == 0u &&
				candidate->GetComponent<PossessableComponent>() == nullptr &&
				candidate->GetComponent<SkinnedModelComponent>() != nullptr)
			{
				return candidate;
			}
		}
		return nullptr;
	}

	void PossessionSystem::EvaluateLineThreat(
		ActorManager& actorManager,
		const DirectX::SimpleMath::Vector3& startPos,
		const DirectX::SimpleMath::Vector3& endPos,
		uint32_t playerFactionMask
	)
	{
		m_visualState.hasThreat = false;
		m_visualState.isLineThreatened = false;
		float closestThreatDist = FLT_MAX;

		// Always track the primary combat focus (locked-on hostile, or nearest active hostile) so the camera stays on the Boss.
		Actor* focusHostile = (m_savedLockOnTargetID != INVALID_ACTOR_ID) ? actorManager.GetActor(m_savedLockOnTargetID) : nullptr;
		if (focusHostile && (!focusHostile->IsActive() || (focusHostile->GetComponent<HealthComponent>() && focusHostile->GetComponent<HealthComponent>()->isDead())))
		{
			focusHostile = nullptr;
		}
		if (focusHostile != nullptr)
		{
			if (auto* fTrans = focusHostile->GetComponent<TransformComponent>())
			{
				m_visualState.hasThreat = true;
				m_visualState.threatPos = fTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f);
			}
		}

		for (FactionComponent* faction : actorManager.GetActiveComponents<FactionComponent>())
		{
			if (!faction || !faction->IsTargetable()) continue;
			if ((faction->GetHostileMask() & playerFactionMask) == 0u) continue;
			Actor* hostile = faction->GetOwner();
			if (!hostile || !hostile->IsActive()) continue;
			if (const auto* health = hostile->GetComponent<HealthComponent>())
			{
				if (health->isDead()) continue;
			}
			auto* trans = hostile->GetComponent<TransformComponent>();
			if (!trans) continue;

			const DirectX::SimpleMath::Vector3 hostileCenter = trans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f);
			const float segDist = ComputePointToSegmentDistance(hostileCenter, startPos, endPos);
			if (segDist < closestThreatDist)
			{
				closestThreatDist = segDist;
				if (!m_visualState.hasThreat)
				{
					m_visualState.hasThreat = true;
					m_visualState.threatPos = hostileCenter;
				}
			}

			// Flag the tether red when a non-staggered hostile sits close enough to cleave across the line.
			const auto* bb = hostile->GetComponent<CombatBlackBoard>();
			const bool isStaggered = (bb != nullptr && bb->currentStance == CombatStance::Staggered);
			const bool isInLongRecovery = (bb != nullptr && !bb->isAttacking && bb->actionCooldownTimer > 0.35f);
			if (!isStaggered && !isInLongRecovery && segDist <= m_interceptDangerRadius)
			{
				m_visualState.isLineThreatened = true;
			}
		}
	}

	void PossessionSystem::OrientActorTowardTarget(Actor* actor, Actor* target) const
	{
		if (!actor || !target) return;
		auto* actorTrans = actor->GetComponent<TransformComponent>();
		auto* targetTrans = target->GetComponent<TransformComponent>();
		if (!actorTrans || !targetTrans) return;

		DirectX::SimpleMath::Vector3 toTarget = targetTrans->GetPosition() - actorTrans->GetPosition();
		toTarget.y = 0.0f;
		if (toTarget.LengthSquared() < 1e-4f) return;
		toTarget.Normalize();
		// Match CharacterMovementComponent facing convention (+PI) so characters face toward the target.
		const float yaw = std::atan2(toTarget.x, toTarget.z) + DirectX::XM_PI;
		actorTrans->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, yaw, 0.0f));
	}

	void PossessionSystem::ApplySwapSurgeBuff(Actor* vessel, bool wasNearMiss) const
	{
		if (!vessel) return;
		auto* bb = vessel->GetComponent<CombatBlackBoard>();
		auto* possessable = vessel->GetComponent<PossessableComponent>();
		if (!bb || !possessable) return;

		bb->currentStamina = bb->maxStamina;
		bb->currentMana = bb->maxMana;
		bb->soulSurgeTimer = possessable->GetSwapSurgeDuration();
		bb->soulSurgeDamageMultiplier = wasNearMiss
			? possessable->GetNearMissSurgeDamageMultiplier()
			: possessable->GetSwapSurgeDamageMultiplier();
		bb->soulSurgeStaminaDamageMultiplier = wasNearMiss
			? (possessable->GetSwapSurgeStaminaMultiplier() * 1.25f)
			: possessable->GetSwapSurgeStaminaMultiplier();
	}

	void PossessionSystem::LaunchSlingshotFlight(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* sourceActor,
		Actor* targetVessel,
		ActorID lockedTargetID,
		const PossessionCallbacks& callbacks
	)
	{
		if (!sourceActor || !targetVessel) return;
		auto* srcTrans = sourceActor->GetComponent<TransformComponent>();
		auto* dstTrans = targetVessel->GetComponent<TransformComponent>();
		if (!srcTrans || !dstTrans) return;

		m_sourceVesselID = sourceActor->GetID();
		m_flightTargetVesselID = targetVessel->GetID();
		if (lockedTargetID != INVALID_ACTOR_ID)
		{
			m_savedLockOnTargetID = lockedTargetID;
			m_wasLockedOnBeforeSwap = true;
		}

		m_flightStartPos = GetActorTetherAnchorPos(sourceActor, srcTrans);
		m_flightEndPos = GetActorTetherAnchorPos(targetVessel, dstTrans);
		m_flightElapsed = 0.0f;
		m_minHostileDistInFlight = FLT_MAX;

		DirectX::SimpleMath::Vector3 dir = m_flightEndPos - m_flightStartPos;
		const float dist = dir.Length();
		if (dist > 1e-4f)
		{
			dir /= dist;
		}
		else
		{
			dir = DirectX::SimpleMath::Vector3::UnitZ;
		}
		// Scale flight duration lightly with distance while keeping slow-mo drama crisp (0.36s - 0.56s).
		m_flightDuration = std::clamp(0.32f + dist * 0.0014f, 0.36f, 0.56f);

		m_launchedWithLingeringBait = false;
		if (m_isGhost)
		{
			m_flightSoulActorID = sourceActor->GetID();
		}
		else
		{
			// Track whether the vacated body was mid-attack/cast so landing can confirm Lingering Bait feedback.
			if (const auto* srcSM = sourceActor->GetComponent<CombatStateMachineComponent>())
			{
				m_launchedWithLingeringBait = srcSM->IsAttacking();
			}
			// Let the vacated vessel finish its active attack/spell and briefly hold aggro while the Soul launches.
			ActorFactory::ReleaseVessel(sourceActor, actorManager, true);
			m_lingeringVesselID = sourceActor->GetID();
			m_lingeringTimer = m_lingeringMaxDuration;

			Actor* ghost = FindReusableGhostActor(actorManager, sourceActor);
			m_flightSoulActorID = ghost ? ghost->GetID() : INVALID_ACTOR_ID;
		}

		if (Actor* soul = actorManager.GetActor(m_flightSoulActorID))
		{
			soul->SetActive(true);
			soul->SetVisible(true);
			auto* animator = soul->GetComponent<AnimatorComponent>();
			bool hasDedicatedFlightClip = false;
			ResolveSoulFlightClip(animator, hasDedicatedFlightClip);
			if (auto* trans = soul->GetComponent<TransformComponent>())
			{
				ApplySoulFlightTransform(trans, m_flightStartPos, dir, 0.0f, !hasDedicatedFlightClip);
			}
			if (auto* model = soul->GetComponent<SkinnedModelComponent>())
			{
				model->SetVisible(true);
				model->SetGhostMode(true);
			}
			if (animator)
			{
				DriveSoulFlightPose(animator, 0.0f, true);
			}
			if (auto* input = soul->GetComponent<PlayerInputComponent>())
			{
				input->SetInputEnabled(false);
			}
			if (auto* move = soul->GetComponent<CharacterMovementComponent>())
			{
				move->SetMovementEnabled(false);
			}
			if (auto* rb = soul->GetComponent<RigidBodyComponent>())
			{
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
				rb->SetKinematic(true);
			}

			// Make the flying Soul a real 1-HP targetable actor with enemy-weapon collision enabled so sweeps and shockwaves can slice it.
			auto* faction = soul->GetComponent<FactionComponent>();
			if (!faction) faction = soul->AddComponent<FactionComponent>();
			faction->SetFactionMask(1u);
			faction->SetHostileMask(0u);
			faction->SetTargetable(true);

			auto* health = soul->GetComponent<HealthComponent>();
			if (!health) health = soul->AddComponent<HealthComponent>();
			health->SetMaxHealth(1.0f);
			health->SetCurrentHealth(1.0f);
			health->SetGameplayInvincible(false);
			health->SetInvincible(false);

			auto* col = soul->GetComponent<CapsuleColliderComponent>();
			if (!col)
			{
				col = soul->AddComponent<CapsuleColliderComponent>();
				col->Initialize(GameConstants::Ghost::ColliderRadius, GameConstants::Ghost::ColliderHeight);
				col->SetOffset(DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::ColliderVerticalOffset, 0.0f));
			}
			if (col)
			{
				col->SetEnabled(true);
				col->SetTrigger(false);
				col->SetCollisionLayer(CollisionLayer::Layer_Player);
				col->SetCollisionMask(
					CollisionLayer::Layer_Environment |
					CollisionLayer::Layer_Ground |
					CollisionLayer::Layer_Wall |
					CollisionLayer::Layer_EnemyWeapon
				);
			}
		}

		if (gameContext.postProcessSystem != nullptr)
		{
			gameContext.postProcessSystem->TriggerGlobalImpactPulse(0.014f, 0.10f, 0.25f, 0.18f);
		}

		m_visualState.startPos = m_flightStartPos;
		m_visualState.endPos = m_flightEndPos;
		m_visualState.soulPos = m_flightStartPos;
		m_visualState.flightDir = dir;
		m_visualState.sourceVesselID = m_sourceVesselID;
		m_visualState.targetVesselID = m_flightTargetVesselID;
		m_visualState.soulActorID = m_flightSoulActorID;
		SetPhase(SlingshotPhase::InFlight, callbacks);
	}

	void PossessionSystem::TriggerSoulIntercept(
		GameContext& gameContext,
		ActorManager& actorManager,
		const DirectX::SimpleMath::Vector3& impactPos,
		const PossessionCallbacks& callbacks
	)
	{
		if (m_phase == SlingshotPhase::Intercepted) return;
		m_interceptHoldTimer = 0.0f;
		m_gameOverDispatched = false;
		m_visualState.interceptPos = impactPos;

		if (Actor* soul = actorManager.GetActor(m_flightSoulActorID))
		{
			if (auto* particle = soul->GetComponent<ParticleComponent>())
			{
				HEIN::CombatImpactDesc impact;
				impact.contactPoint = impactPos;
				impact.contactNormal = DirectX::SimpleMath::Vector3::Up;
				impact.intensity = 2.0f;
				impact.impactType = HEIN::CombatImpactType::GuardBreak;
				particle->OnCombatImpact(impact);
			}
			if (auto* model = soul->GetComponent<SkinnedModelComponent>())
			{
				model->TriggerHitFlash(DirectX::SimpleMath::Color(1.0f, 0.15f, 0.15f, 1.0f), 0.35f);
			}
		}

		if (gameContext.postProcessSystem != nullptr)
		{
			gameContext.postProcessSystem->TriggerGlobalImpactPulse(0.042f, 0.28f, 0.65f, 0.50f);
		}
		SetPhase(SlingshotPhase::Intercepted, callbacks);
	}

	Actor* PossessionSystem::RecoverFromNonLethalIntercept(
		GameContext& gameContext,
		ActorManager& actorManager,
		const DirectX::SimpleMath::Vector3& impactPos,
		const PossessionCallbacks& callbacks
	)
	{
		// In non-lethal sparring zones, bounce the Soul cleanly back into its source vessel with diagnostic feedback.
		if (Actor* soul = actorManager.GetActor(m_flightSoulActorID))
		{
			if (auto* particle = soul->GetComponent<ParticleComponent>())
			{
				HEIN::CombatImpactDesc impact;
				impact.contactPoint = impactPos;
				impact.contactNormal = DirectX::SimpleMath::Vector3::Up;
				impact.intensity = 1.6f;
				impact.impactType = HEIN::CombatImpactType::GuardBreak;
				particle->OnCombatImpact(impact);
			}
			soul->SetActive(false);
			soul->SetVisible(false);
			if (auto* faction = soul->GetComponent<FactionComponent>())
			{
				faction->SetTargetable(false);
			}
			if (auto* model = soul->GetComponent<SkinnedModelComponent>())
			{
				model->SetVisible(false);
			}
			if (auto* health = soul->GetComponent<HealthComponent>())
			{
				health->SetCurrentHealth(health->GetMaxHealth());
			}
		}

		Actor* restoreVessel = actorManager.GetActor(m_sourceVesselID);
		if (!restoreVessel || restoreVessel->GetActorType() == ActorType::Ghost)
		{
			restoreVessel = actorManager.GetActor(m_flightTargetVesselID);
		}
		if (restoreVessel != nullptr)
		{
			if (m_lingeringVesselID == restoreVessel->GetID())
			{
				m_lingeringVesselID = INVALID_ACTOR_ID;
				m_lingeringTimer = 0.0f;
			}
			ActorFactory::PossessVessel(restoreVessel, actorManager, &gameContext);
			RegisterVessel(restoreVessel);
		}

		if (gameContext.postProcessSystem != nullptr)
		{
			gameContext.postProcessSystem->TriggerGlobalImpactPulse(0.032f, 0.22f, 0.55f, 0.38f);
		}

		m_isGhost = false;
		m_isDying = false;
		m_targetVesselID = INVALID_ACTOR_ID;
		m_flightTargetVesselID = INVALID_ACTOR_ID;
		m_flightSoulActorID = INVALID_ACTOR_ID;
		m_visualState.soulActorID = INVALID_ACTOR_ID;
		m_swapCooldownTimer = 0.50f;
		m_activeSwapCooldownMax = 0.50f;
		m_phase = SlingshotPhase::None;
		m_visualState.phase = SlingshotPhase::None;

		if (restoreVessel != nullptr)
		{
			if (callbacks.onVesselPossessed)
			{
				callbacks.onVesselPossessed(restoreVessel, m_wasLockedOnBeforeSwap, m_savedLockOnTargetID, false);
			}
			Messenger::Dispatch(restoreVessel->GetID(), GameplayMessage::COMBAT_SOUL_SLING_INTERCEPT);
		}
		else
		{
			SetPhase(SlingshotPhase::None, callbacks);
		}
		return restoreVessel;
	}

	void PossessionSystem::CompleteSlingshotLanding(
		GameContext& gameContext,
		ActorManager& actorManager,
		const PossessionCallbacks& callbacks
	)
	{
		Actor* targetVessel = actorManager.GetActor(m_flightTargetVesselID);

		// Deactivate and hide the transient Soul actor cleanly.
		if (Actor* soul = actorManager.GetActor(m_flightSoulActorID))
		{
			soul->SetActive(false);
			soul->SetVisible(false);
			if (auto* faction = soul->GetComponent<FactionComponent>())
			{
				faction->SetTargetable(false);
			}
			if (auto* model = soul->GetComponent<SkinnedModelComponent>())
			{
				model->SetVisible(false);
			}
			if (auto* trans = soul->GetComponent<TransformComponent>())
			{
				DirectX::SimpleMath::Vector3 euler = trans->GetRotationEuler();
				trans->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
			}
			if (auto* animator = soul->GetComponent<AnimatorComponent>())
			{
				animator->SetLocomotionDriven(true);
			}
			actorManager.InvalidateComponentCache();
		}

		const bool wasNearMiss = (m_minHostileDistInFlight <= m_nearMissRadius);
		const ActorID savedLockTarget = m_savedLockOnTargetID;
		const bool preserveLock = m_wasLockedOnBeforeSwap;

		if (targetVessel != nullptr)
		{
			ActorFactory::PossessVessel(targetVessel, actorManager, &gameContext);
			RegisterVessel(targetVessel);
			ApplySwapSurgeBuff(targetVessel, wasNearMiss);

			if (Actor* lockedEnemy = actorManager.GetActor(savedLockTarget))
			{
				OrientActorTowardTarget(targetVessel, lockedEnemy);
			}

			// If no lingering decoy is active, immediately point hostile AI toward the newly possessed vessel.
			if (m_lingeringVesselID == INVALID_ACTOR_ID)
			{
				for (BehaviourTreeComponent* bt : actorManager.GetActiveComponents<BehaviourTreeComponent>())
				{
					if (bt)
					{
						bt->SetTargetID(targetVessel->GetID());
					}
				}
			}

			if (gameContext.postProcessSystem != nullptr)
			{
				const float pulsePower = wasNearMiss ? 1.5f : 1.0f;
				gameContext.postProcessSystem->TriggerGlobalImpactPulse(
					0.016f * pulsePower,
					0.12f * pulsePower,
					0.30f * pulsePower,
					0.22f
				);
			}
		}

		m_isGhost = false;
		m_isDying = false;
		m_deathFreezeTimer = 0.0f;
		m_targetVesselID = INVALID_ACTOR_ID;
		const auto* targetPossess = targetVessel ? targetVessel->GetComponent<PossessableComponent>() : nullptr;
		const float swapCd = targetPossess ? std::max(0.0f, targetPossess->GetSwapCooldown()) : m_baseSwapCooldown;
		m_activeSwapCooldownMax = std::max(0.05f, swapCd);
		m_swapCooldownTimer = swapCd;
		m_flightTargetVesselID = INVALID_ACTOR_ID;
		m_flightSoulActorID = INVALID_ACTOR_ID;
		m_visualState.soulActorID = INVALID_ACTOR_ID;

		if (targetVessel != nullptr && callbacks.onVesselPossessed)
		{
			// Let onVesselPossessed capture the final Bullet-Cam pose and rebuild Lock-On on the new vessel cleanly.
			m_phase = SlingshotPhase::None;
			m_visualState.phase = SlingshotPhase::None;
			callbacks.onVesselPossessed(targetVessel, preserveLock, savedLockTarget, wasNearMiss);

			// Emit Soul Slingshot mastery outcome messages after observer registration switches to the new vessel.
			if (wasNearMiss)
			{
				Messenger::Dispatch(targetVessel->GetID(), GameplayMessage::COMBAT_SOUL_SLING_NEAR_MISS);
			}
			else if (m_launchedWithLingeringBait)
			{
				Messenger::Dispatch(targetVessel->GetID(), GameplayMessage::COMBAT_SOUL_SLING_LINGER_BAIT);
			}
			else
			{
				Messenger::Dispatch(targetVessel->GetID(), GameplayMessage::COMBAT_SOUL_SLING_SURGE);
			}
			m_launchedWithLingeringBait = false;
		}
		else
		{
			m_launchedWithLingeringBait = false;
			SetPhase(SlingshotPhase::None, callbacks);
		}
	}

	Actor* PossessionSystem::UpdatePossessionInput(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* player,
		bool isPlaying,
		float rawDt,
		float worldDt,
		ActorID lockedTargetID,
		const PossessionCallbacks& callbacks
	)
	{
		m_targetVesselID = INVALID_ACTOR_ID;
		Actor* newlyPossessedVessel = nullptr;
		const float safeRawDt = std::clamp(rawDt, 0.0f, 0.05f);

		UpdateTimeScale(safeRawDt);
		UpdateLingeringVessel(actorManager, worldDt, player);

		if (!isPlaying || m_isDying)
		{
			return nullptr;
		}

		// Tick swap cooldown down in real time and clear instantly when the active vessel lands a Perfect Parry.
		if (m_swapCooldownTimer > 0.0f)
		{
			m_swapCooldownTimer = std::max(0.0f, m_swapCooldownTimer - safeRawDt);
		}
		if (player != nullptr)
		{
			if (auto* bb = player->GetComponent<CombatBlackBoard>())
			{
				if (bb->parryResetSwapPending)
				{
					bb->parryResetSwapPending = false;
					m_swapCooldownTimer = 0.0f;
				}
			}
		}

		// Live 1-HP Ghost vulnerability and death check while roaming outside a Vessel.
		const bool isLiveGhostActor = (player != nullptr) && (m_isGhost || player->GetActorType() == ActorType::Ghost);
		if (isLiveGhostActor && m_phase == SlingshotPhase::None)
		{
			if (!m_isGhost)
			{
				m_isGhost = true;
			}

			// Ensure the active Ghost always accepts enemy weapon hits even if loaded from an older scene mask.
			if (auto* ghostCol = player->GetComponent<CapsuleColliderComponent>())
			{
				const uint32_t requiredMask =
					CollisionLayer::Layer_Environment |
					CollisionLayer::Layer_Ground |
					CollisionLayer::Layer_Wall |
					CollisionLayer::Layer_EnemyWeapon;
				if ((ghostCol->GetCollisionMask() & CollisionLayer::Layer_EnemyWeapon) == 0u)
				{
					ghostCol->SetCollisionMask(ghostCol->GetCollisionMask() | requiredMask);
				}
				ghostCol->SetEnabled(true);
				ghostCol->SetTrigger(false);
				ghostCol->SetCollisionLayer(CollisionLayer::Layer_Player);
			}

			auto* ghostHealth = player->GetComponent<HealthComponent>();
			if (!ghostHealth)
			{
				ghostHealth = player->AddComponent<HealthComponent>();
				ghostHealth->SetMaxHealth(1.0f);
				ghostHealth->SetCurrentHealth(1.0f);
			}
			ghostHealth->SetGameplayInvincible(false);
			ghostHealth->SetInvincible(false);

			const auto* ghostTrans = player->GetComponent<TransformComponent>();
			const DirectX::SimpleMath::Vector3 ghostCenter = ghostTrans
				? (ghostTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f))
				: DirectX::SimpleMath::Vector3::Zero;
			bool ghostStruck = ghostHealth->isDead();
			bool struckByNonLethalHostile = false;

			// Also verify active hostile weapon sweeps directly so fast Boss swings always shatter the 1-HP Ghost.
			if (!ghostStruck)
			{
				for (FactionComponent* faction : actorManager.GetActiveComponents<FactionComponent>())
				{
					if (!faction || !faction->IsTargetable()) continue;
					if ((faction->GetHostileMask() & 1u) == 0u) continue;
					Actor* hostile = faction->GetOwner();
					if (!hostile || !hostile->IsActive()) continue;
					if (const auto* hHealth = hostile->GetComponent<HealthComponent>())
					{
						if (hHealth->isDead()) continue;
					}
					const auto* hostileSM = hostile->GetComponent<CombatStateMachineComponent>();
					if (!hostileSM || !hostileSM->IsAttacking()) continue;

					bool hasActiveWeaponHitbox = false;
					for (ActorID childID : hostile->GetChildren())
					{
						if (Actor* child = actorManager.GetActor(childID))
						{
							if (auto* dealer = child->GetComponent<DamageDealerComponent>())
							{
								if (dealer->IsActive())
								{
									hasActiveWeaponHitbox = true;
									if (const auto* weaponTrans = child->GetComponent<TransformComponent>())
									{
										if (DirectX::SimpleMath::Vector3::Distance(ghostCenter, weaponTrans->GetPosition()) <= m_interceptHitRadius)
										{
											ghostStruck = true;
											if (const auto* hBB = hostile->GetComponent<CombatBlackBoard>())
											{
												struckByNonLethalHostile = hBB->nonLethalCombat;
											}
											break;
										}
									}
								}
							}
						}
					}
					if (!ghostStruck && hasActiveWeaponHitbox)
					{
						if (const auto* hostileTrans = hostile->GetComponent<TransformComponent>())
						{
							const DirectX::SimpleMath::Vector3 hostileCenter = hostileTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f);
							if (DirectX::SimpleMath::Vector3::Distance(ghostCenter, hostileCenter) <= (m_interceptHitRadius + 8.0f))
							{
								ghostStruck = true;
								if (const auto* hBB = hostile->GetComponent<CombatBlackBoard>())
								{
									struckByNonLethalHostile = hBB->nonLethalCombat;
								}
							}
						}
					}
					if (ghostStruck) break;
				}
			}

			if (ghostStruck)
			{
				if (struckByNonLethalHostile)
				{
					ghostHealth->SetCurrentHealth(1.0f);
					Messenger::Dispatch(player->GetID(), GameplayMessage::COMBAT_SOUL_SLING_INTERCEPT);
					return nullptr;
				}
				ghostHealth->SetCurrentHealth(0.0f);
				m_flightSoulActorID = player->GetID();
				TriggerSoulIntercept(gameContext, actorManager, ghostCenter, callbacks);
				return nullptr;
			}
		}

		// Intercepted kill-cam hold: keep world in dramatic 0.08x slow-mo briefly before Game Over.
		if (m_phase == SlingshotPhase::Intercepted)
		{
			m_interceptHoldTimer += safeRawDt;
			if (!m_gameOverDispatched && m_interceptHoldTimer >= m_interceptHoldDuration)
			{
				m_gameOverDispatched = true;
				if (callbacks.onSoulGameOver)
				{
					callbacks.onSoulGameOver();
				}
			}
			return nullptr;
		}

		// Bullet-cam Soul flight: advance along the arc on rawDt and test live hostile interceptions.
		if (m_phase == SlingshotPhase::InFlight)
		{
			m_flightElapsed += safeRawDt;
			const float u = std::clamp(m_flightElapsed / std::max(0.05f, m_flightDuration), 0.0f, 1.0f);
			// Smoothstep eases departure and impact into the destination vessel.
			const float smoothU = u * u * (3.0f - 2.0f * u);
			DirectX::SimpleMath::Vector3 soulPos = DirectX::SimpleMath::Vector3::Lerp(m_flightStartPos, m_flightEndPos, smoothU);
			soulPos.y += std::sin(u * DirectX::XM_PI) * m_flightArcHeight;

			DirectX::SimpleMath::Vector3 flightDir = m_flightEndPos - m_flightStartPos;
			if (flightDir.LengthSquared() > 1e-4f) flightDir.Normalize();

			Actor* soul = actorManager.GetActor(m_flightSoulActorID);
			if (soul != nullptr)
			{
				auto* animator = soul->GetComponent<AnimatorComponent>();
				bool hasDedicatedFlightClip = false;
				ResolveSoulFlightClip(animator, hasDedicatedFlightClip);
				if (auto* trans = soul->GetComponent<TransformComponent>())
				{
					ApplySoulFlightTransform(trans, soulPos, flightDir, u, !hasDedicatedFlightClip);
				}
				if (animator)
				{
					DriveSoulFlightPose(animator, u, false);
				}
			}

			m_visualState.soulPos = soulPos;
			m_visualState.flightDir = flightDir;
			EvaluateLineThreat(actorManager, soulPos, m_flightEndPos, 1u);

			// Check if any hostile hit the flying Soul via DamageSystem/Shockwave OR via active weapon sweep proximity.
			bool intercepted = false;
			bool interceptedByNonLethal = false;
			if (soul != nullptr)
			{
				if (const auto* soulHealth = soul->GetComponent<HealthComponent>())
				{
					if (soulHealth->isDead())
					{
						intercepted = true;
					}
				}
			}

			for (FactionComponent* faction : actorManager.GetActiveComponents<FactionComponent>())
			{
				if (!faction || !faction->IsTargetable()) continue;
				if ((faction->GetHostileMask() & 1u) == 0u) continue;
				Actor* hostile = faction->GetOwner();
				if (!hostile || !hostile->IsActive()) continue;
				if (const auto* health = hostile->GetComponent<HealthComponent>())
				{
					if (health->isDead()) continue;
				}
				auto* hostileTrans = hostile->GetComponent<TransformComponent>();
				if (!hostileTrans) continue;

				const DirectX::SimpleMath::Vector3 hostileCenter = hostileTrans->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f);
				const float distToSoul = DirectX::SimpleMath::Vector3::Distance(soulPos, hostileCenter);
				m_minHostileDistInFlight = std::min(m_minHostileDistInFlight, distToSoul);

				auto* hostileSM = hostile->GetComponent<CombatStateMachineComponent>();
				auto* hostileBB = hostile->GetComponent<CombatBlackBoard>();

				// Any ready hostile standing in the middle reacts with a quick intercept swing at the passing Soul.
				if (hostileSM && hostileBB &&
					!hostileSM->IsAttacking() &&
					hostileBB->currentStance != CombatStance::Staggered &&
					hostileBB->actionCooldownTimer <= 0.25f)
				{
					const float interceptReach = std::max(hostileBB->maxAttackRange + 14.0f, 44.0f);
					const float segDist = ComputePointToSegmentDistance(hostileCenter, soulPos, m_flightEndPos);
					if (distToSoul <= interceptReach || segDist <= m_interceptDangerRadius)
					{
						DirectX::SimpleMath::Vector3 toSoul = soulPos - hostileTrans->GetPosition();
						toSoul.y = 0.0f;
						if (toSoul.LengthSquared() > 1e-4f)
						{
							toSoul.Normalize();
							hostileTrans->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, std::atan2(toSoul.x, toSoul.z), 0.0f));
						}
						if (auto* bt = hostile->GetComponent<BehaviourTreeComponent>())
						{
							if (m_flightSoulActorID != INVALID_ACTOR_ID)
							{
								bt->SetTargetID(m_flightSoulActorID);
							}
						}
						Messenger::Dispatch(hostile->GetID(), GameplayMessage::COMBAT_ACTION_ATTACK);
					}
				}

				// Swept proximity check against active weapon hitboxes so high-speed Soul flight never tunnels through a blade.
				if (hostileSM && hostileSM->IsAttacking())
				{
					bool hasActiveWeaponHitbox = false;
					bool hitByThisHostile = false;
					for (ActorID childID : hostile->GetChildren())
					{
						if (Actor* child = actorManager.GetActor(childID))
						{
							if (auto* dealer = child->GetComponent<DamageDealerComponent>())
							{
								if (dealer->IsActive())
								{
									hasActiveWeaponHitbox = true;
									if (auto* weaponTrans = child->GetComponent<TransformComponent>())
									{
										if (DirectX::SimpleMath::Vector3::Distance(soulPos, weaponTrans->GetPosition()) <= m_interceptHitRadius)
										{
											hitByThisHostile = true;
										}
									}
								}
							}
						}
					}
					if (hasActiveWeaponHitbox && distToSoul <= (m_interceptHitRadius + 8.0f))
					{
						hitByThisHostile = true;
					}
					if (hitByThisHostile)
					{
						intercepted = true;
						if (hostileBB && hostileBB->nonLethalCombat)
						{
							interceptedByNonLethal = true;
						}
					}
				}
			}

			if (intercepted)
			{
				if (interceptedByNonLethal)
				{
					return RecoverFromNonLethalIntercept(gameContext, actorManager, soulPos, callbacks);
				}
				TriggerSoulIntercept(gameContext, actorManager, soulPos, callbacks);
				return nullptr;
			}

			if (u >= 1.0f)
			{
				Actor* landedVessel = actorManager.GetActor(m_flightTargetVesselID);
				CompleteSlingshotLanding(gameContext, actorManager, callbacks);
				return landedVessel;
			}
			return nullptr;
		}

		// Hold-Q Slow-Mo Aiming Phase
		if (m_phase == SlingshotPhase::Aiming)
		{
			m_aimElapsed += safeRawDt;
			m_visualState.aimTensionRatio = std::clamp(m_aimElapsed / std::max(0.1f, m_maxAimDuration), 0.0f, 1.0f);

			Actor* chosenTarget = PickRegisteredTargetVessel(gameContext, actorManager, player);
			if (!chosenTarget || !player)
			{
				const auto* playerPossess = player ? player->GetComponent<PossessableComponent>() : nullptr;
				const float cancelCd = playerPossess ? std::max(0.0f, playerPossess->GetCancelAimCooldown()) : m_cancelAimCooldown;
				SetPhase(SlingshotPhase::None, callbacks);
				m_activeSwapCooldownMax = std::max(0.05f, cancelCd);
				m_swapCooldownTimer = cancelCd;
				return nullptr;
			}

			m_targetVesselID = chosenTarget->GetID();
			const auto* srcTrans = player->GetComponent<TransformComponent>();
			const auto* dstTrans = chosenTarget->GetComponent<TransformComponent>();
			if (srcTrans && dstTrans)
			{
				const DirectX::SimpleMath::Vector3 startPos = GetActorTetherAnchorPos(player, srcTrans);
				const DirectX::SimpleMath::Vector3 endPos = GetActorTetherAnchorPos(chosenTarget, dstTrans);
				DirectX::SimpleMath::Vector3 dir = endPos - startPos;
				if (dir.LengthSquared() > 1e-4f) dir.Normalize();

				m_visualState.startPos = startPos;
				m_visualState.endPos = endPos;
				m_visualState.soulPos = startPos;
				m_visualState.flightDir = dir;
				m_visualState.sourceVesselID = player->GetID();
				m_visualState.targetVesselID = chosenTarget->GetID();
				EvaluateLineThreat(actorManager, startPos, endPos, 1u);
			}

			if (InputManager::WasActionReleased(gameContext, InputAction::Possess))
			{
				LaunchSlingshotFlight(gameContext, actorManager, player, chosenTarget, lockedTargetID, callbacks);
				return nullptr;
			}
			if (m_aimElapsed >= m_maxAimDuration || !InputManager::IsActionDown(gameContext, InputAction::Possess))
			{
				// Aim hold cap expired without releasing: cancel cleanly back to 1.0x so slow-mo cannot be held forever.
				const auto* playerPossess = player ? player->GetComponent<PossessableComponent>() : nullptr;
				const float cancelCd = playerPossess ? std::max(0.0f, playerPossess->GetCancelAimCooldown()) : m_cancelAimCooldown;
				SetPhase(SlingshotPhase::None, callbacks);
				m_activeSwapCooldownMax = std::max(0.05f, cancelCd);
				m_swapCooldownTimer = cancelCd;
				return nullptr;
			}
			return nullptr;
		}

		// Normal Gameplay Phase: walk-up attunement (tap Q near unregistered/dormant body) OR Hold-Q slingshot start.
		if (player != nullptr)
		{
			Actor* nearbyVessel = FindNearbyUnregisteredOrDormantVessel(actorManager, player, !m_isGhost);
			if (nearbyVessel != nullptr)
			{
				m_targetVesselID = nearbyVessel->GetID();
			}

			if (InputManager::WasActionPressed(gameContext, InputAction::Possess))
			{
				if (nearbyVessel != nullptr)
				{
					// Immediate attune + possess when standing right next to a new Vessel (or reclaiming in Ghost mode).
					if (m_isGhost)
					{
						player->SetActive(false);
						player->SetVisible(false);
						if (auto* faction = player->GetComponent<FactionComponent>())
						{
							faction->SetTargetable(false);
						}
						actorManager.InvalidateComponentCache();
						if (auto* rb = player->GetComponent<RigidBodyComponent>())
						{
							rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
							rb->SetKinematic(true);
						}
						if (auto* model = player->GetComponent<SkinnedModelComponent>())
						{
							model->SetVisible(false);
						}
					}
					else
					{
						ActorFactory::ReleaseVessel(player, actorManager, false);
					}

					ActorFactory::PossessVessel(nearbyVessel, actorManager, &gameContext);
					RegisterVessel(nearbyVessel);
					if (Actor* lockedEnemy = actorManager.GetActor(lockedTargetID))
					{
						OrientActorTowardTarget(nearbyVessel, lockedEnemy);
					}

					m_isGhost = false;
					m_isDying = false;
					m_deathFreezeTimer = 0.0f;
					m_targetVesselID = INVALID_ACTOR_ID;
					newlyPossessedVessel = nearbyVessel;

					if (callbacks.onVesselPossessed)
					{
						callbacks.onVesselPossessed(nearbyVessel, lockedTargetID != INVALID_ACTOR_ID, lockedTargetID, false);
					}
				}
				else if (m_swapCooldownTimer <= 0.0f)
				{
					Actor* registeredTarget = PickRegisteredTargetVessel(gameContext, actorManager, player);
					if (registeredTarget != nullptr)
					{
						// Save Lock-On target and seed visual anchors BEFORE pushing TransitCameraMode so frame 1 faces the Boss.
						m_savedLockOnTargetID = lockedTargetID;
						m_wasLockedOnBeforeSwap = (lockedTargetID != INVALID_ACTOR_ID);
						m_aimElapsed = 0.0f;
						m_targetVesselID = registeredTarget->GetID();
						m_visualState.aimTensionRatio = 0.0f;
						if (const auto* srcTrans = player->GetComponent<TransformComponent>())
						{
							if (const auto* dstTrans = registeredTarget->GetComponent<TransformComponent>())
							{
								const DirectX::SimpleMath::Vector3 startPos = GetActorTetherAnchorPos(player, srcTrans);
								const DirectX::SimpleMath::Vector3 endPos = GetActorTetherAnchorPos(registeredTarget, dstTrans);
								DirectX::SimpleMath::Vector3 dir = endPos - startPos;
								if (dir.LengthSquared() > 1e-4f) dir.Normalize();
								m_visualState.startPos = startPos;
								m_visualState.endPos = endPos;
								m_visualState.soulPos = startPos;
								m_visualState.flightDir = dir;
								m_visualState.sourceVesselID = player->GetID();
								m_visualState.targetVesselID = registeredTarget->GetID();
								m_visualState.soulActorID = m_isGhost ? player->GetID() : INVALID_ACTOR_ID;
								EvaluateLineThreat(actorManager, startPos, endPos, 1u);
							}
						}
						SetPhase(SlingshotPhase::Aiming, callbacks);
					}
				}
			}
		}

		// Keep the legacy boxy PossessPrompt hidden; nearby vessels are signaled visually via the center dot indicator.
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
			promptActor->SetVisible(false);
			if (auto* ui = promptActor->GetComponent<UIButtonComponent>())
			{
				ui->SetVisible(false);
			}
		}

		return newlyPossessedVessel;
	}

	bool PossessionSystem::UpdatePlayerDeathTransition(
		ActorManager& actorManager,
		Actor* playerDiedActor,
		Actor* enemyActor,
		float deltaTime,
		const std::function<void(Actor*)>& onGhostActivated,
		const std::function<void()>& onNoVesselsLeftGameOver
	)
	{
		if (playerDiedActor != nullptr && !m_isGhost)
		{
			if (!m_isDying)
			{
				// Brief shatter hitstop before ejecting the 1-HP Soul into live combat.
				m_isDying = true;
				m_deathFreezeTimer = static_cast<float>(m_deathFreezeFrames) / 60.0f;
				m_phase = SlingshotPhase::None;
				m_worldTimeScale = 1.0f;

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
				if (auto* sm = playerDiedActor->GetComponent<CombatStateMachineComponent>())
				{
					sm->ChangeState("Death", 0.10f);
					sm->ApplyPendingState();
				}
				else if (auto* animator = playerDiedActor->GetComponent<AnimatorComponent>())
				{
					animator->SetLocomotionDriven(false);
					animator->CrossfadeAnimation("Death", 0.10f, true);
				}
				m_deathAnimTimer = m_deathAnimDuration;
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

			// Vessel shatter finished: check if any backup Vessel still exists before spawning the 1-HP live Ghost.
			m_isDying = false;
			m_isDeathAnimPlaying = false;
			m_deathFreezeTimer = 0.0f;
			m_deathAnimTimer = 0.0f;

			DirectX::SimpleMath::Vector3 deathPos = DirectX::SimpleMath::Vector3::Zero;
			if (auto* transform = playerDiedActor->GetComponent<TransformComponent>())
			{
				deathPos = transform->GetPosition();
			}

			const bool hasBackupVessel = HasAnyOtherAvailableVessel(actorManager, playerDiedActor);

			// Destroy shattered Vessel and its attached child weapons.
			for (ActorID childID : playerDiedActor->GetChildren())
			{
				actorManager.DestroyID(childID);
			}
			actorManager.DestroyID(playerDiedActor->GetID());

			if (!hasBackupVessel)
			{
				if (onNoVesselsLeftGameOver)
				{
					onNoVesselsLeftGameOver();
				}
				return false;
			}

			// Clamp Ghost spawn elevation cleanly to ground surface.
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
					if (!aabbComp->IsGround() && (aabbComp->GetCollisionLayer() & (CollisionLayer::Layer_Environment | CollisionLayer::Layer_Ground)) == 0) return;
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

			Actor* ghost = FindReusableGhostActor(actorManager, playerDiedActor);
			if (ghost != nullptr && ghost != playerDiedActor)
			{
				ghost->SetActive(true);
				ghost->SetVisible(true);

				// Live 1-HP Soul: targetable by enemies so the Boss keeps hunting during panic survival.
				auto* ghostFaction = ghost->GetComponent<FactionComponent>();
				if (!ghostFaction) ghostFaction = ghost->AddComponent<FactionComponent>();
				ghostFaction->SetFactionMask(1u);
				ghostFaction->SetHostileMask(0u);
				ghostFaction->SetTargetable(true);
				ghostFaction->SetLockedOn(false);
				ghostFaction->SetTargetID(INVALID_ACTOR_ID);

				auto* ghostHealth = ghost->GetComponent<HealthComponent>();
				if (!ghostHealth) ghostHealth = ghost->AddComponent<HealthComponent>();
				ghostHealth->SetMaxHealth(1.0f);
				ghostHealth->SetCurrentHealth(1.0f);
				ghostHealth->SetGameplayInvincible(false);
				ghostHealth->SetInvincible(false);

				if (auto* ghostInput = ghost->GetComponent<PlayerInputComponent>())
				{
					ghostInput->SetInputEnabled(true);
				}
				auto* animator = ghost->GetComponent<AnimatorComponent>();
				const bool usesMotionMatching = (animator && animator->GetPoseSourceType() == PoseSourceType::MotionMatching);
				if (auto* ghostMove = ghost->GetComponent<CharacterMovementComponent>())
				{
					ghostMove->SetMovementEnabled(true);
					// Keep auto-locomotion enabled so CharacterMovementComponent drives LocomotionDriven(true) without a CombatFSM.
					ghostMove->SetAutoCrossfadeLocomotion(true);
					ghostMove->SetAllowLockOnFacing(false);
				}
				if (auto* model = ghost->GetComponent<SkinnedModelComponent>())
				{
					model->SetVisible(true);
					model->SetGhostMode(true);
				}
				if (animator)
				{
					if (usesMotionMatching)
					{
						animator->SetLocomotionDriven(true);
					}
					else if (animator->HasAnimation("Anim0"))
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
				if (!bb) bb = ghost->AddComponent<CombatBlackBoard>();
				if (bb)
				{
					bb->currentSpeed = 46.0f;
					bb->currentTurnSpeed = 16.0f;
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
					// Preserve authored GroundHoverOffset (0.0 for grounded Motion Matching Mannequin, >0 for floating ghosts).
					rb->SetNeedsInitialSnap(false);
				}
				auto* col = ghost->GetComponent<CapsuleColliderComponent>();
				if (!col)
				{
					col = ghost->AddComponent<CapsuleColliderComponent>();
					col->Initialize(GameConstants::Ghost::ColliderRadius, GameConstants::Ghost::ColliderHeight);
					col->SetOffset(DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::ColliderVerticalOffset, 0.0f));
				}
				if (col)
				{
					col->SetEnabled(true);
					col->SetTrigger(false);
					col->SetCollisionLayer(CollisionLayer::Layer_Player);
					col->SetCollisionMask(
						CollisionLayer::Layer_Environment |
						CollisionLayer::Layer_Ground |
						CollisionLayer::Layer_Wall |
						CollisionLayer::Layer_EnemyWeapon
					);
				}

				ghost->Start();
				m_isGhost = true;

				// Keep all hostile AI hunting the live 1-HP Ghost instead of turning combat off!
				for (BehaviourTreeComponent* bt : actorManager.GetActiveComponents<BehaviourTreeComponent>())
				{
					if (bt)
					{
						bt->SetTargetID(ghost->GetID());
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
				possessable->SetRegistered(possessable->GetStartRegistered());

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
					bb->isSprintExhausted = false;
					bb->currentStamina = bb->maxStamina;
					bb->currentMana = bb->maxMana;
					bb->soulSurgeTimer = 0.0f;
					bb->soulSurgeDamageMultiplier = 1.0f;
					bb->soulSurgeStaminaDamageMultiplier = 1.0f;
					bb->parryResetSwapPending = false;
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
