#include "pch.h"
#include "PossessionControllerComponent.h"
#include "CombatModeComponent.h"
#include "ContextualHintComponent.h"
#include "EncounterTriggerComponent.h"
#include "EquipmentLoadoutComponent.h"
#include "FactionComponent.h"
#include "HealthComponent.h"
#include "MatchFlowControllerComponent.h"
#include "PossessableComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Camera/TransitCameraMode.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/PostProcessVolumeComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/System/PostProcessSystem.h"
#include <algorithm>
#include <cmath>
#include <variant>
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif

namespace HEIN
{
	static const char* GetSlingshotPhaseLabel(SlingshotPhase phase) noexcept
	{
		switch (phase)
		{
		case SlingshotPhase::Aiming:
			return "Aiming";
		case SlingshotPhase::InFlight:
			return "InFlight";
		case SlingshotPhase::Intercepted:
			return "Intercepted";
		case SlingshotPhase::None:
		default:
			return "None";
		}
	}

	static Actor* ResolveControlledPlayerActor(CombatModeComponent* combat, GameContext& gameContext)
	{
		if (!gameContext.actorManager) return nullptr;
		if (combat != nullptr)
		{
			return combat->GetPlayerActor(*gameContext.actorManager);
		}
		if (gameContext.activeViewerActorID != INVALID_ACTOR_ID)
		{
			return gameContext.actorManager->GetActor(gameContext.activeViewerActorID);
		}
		return nullptr;
	}

	static CameraController* ResolveActiveCamera(CombatModeComponent* combat, GameContext& gameContext)
	{
		if (combat != nullptr)
		{
			return combat->GetActiveCameraController(gameContext);
		}
		return gameContext.mainCamera;
	}

	PossessionControllerComponent::PossessionControllerComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	PossessionControllerComponent::~PossessionControllerComponent()
	{
		if (GameContext* ctx = GetGameContext())
		{
			ctx->worldTimeScale = 1.0f;
			if (ctx->postProcessSystem != nullptr)
			{
				ctx->postProcessSystem->ClearRuntimeOverride();
			}
		}
	}

	void PossessionControllerComponent::Start()
	{
		if (GameContext* ctx = GetGameContext())
		{
			ResetForScene(*ctx, ctx->isPlaying);
		}
	}

	void PossessionControllerComponent::ResetForScene(GameContext& gameContext, bool isPlaying)
	{
		if (gameContext.actorManager != nullptr && m_lastTetherVfxActorID != INVALID_ACTOR_ID)
		{
			if (Actor* prev = gameContext.actorManager->GetActor(m_lastTetherVfxActorID))
			{
				if (auto* prevParticle = prev->GetComponent<ParticleComponent>())
				{
					prevParticle->ClearArcRibbon();
				}
			}
		}
		m_lastTetherVfxActorID = INVALID_ACTOR_ID;
		m_tetherPulseTime = 0.0f;
		m_tetherVfxEmitTimer = 0.0f;

		m_possessionSystem.Reset();
		gameContext.worldTimeScale = 1.0f;
		if (gameContext.postProcessSystem != nullptr)
		{
			gameContext.postProcessSystem->ClearRuntimeOverride();
		}

		if (gameContext.actorManager != nullptr)
		{
			m_possessionSystem.RefreshPossessPromptActor(*gameContext.actorManager, isPlaying);
			EnsureSoulSlingHudAndHints(gameContext);

			CombatModeComponent* combat = m_owner ? m_owner->GetComponent<CombatModeComponent>() : nullptr;
			if (Actor* player = ResolveControlledPlayerActor(combat, gameContext))
			{
				m_possessionSystem.SetGhostState(CombatModeComponent::IsActorGhostMode(player));
			}
		}
	}

	void PossessionControllerComponent::RegisterVessel(Actor* vessel)
	{
		m_possessionSystem.RegisterVessel(vessel);
	}

	void PossessionControllerComponent::Update(float deltaTime)
	{
		GameContext* ctx = GetGameContext();
		if (!ctx || !ctx->actorManager || !ctx->isPlaying || ctx->isSimulationPaused) return;

		ActorManager& actorManager = *ctx->actorManager;
		const float rawDt = ctx->rawDeltaTime;
		const float worldDt = deltaTime;
		m_tetherPulseTime += rawDt;
		m_tetherVfxEmitTimer = (std::max)(0.0f, m_tetherVfxEmitTimer - rawDt);

		CombatModeComponent* combat = m_owner ? m_owner->GetComponent<CombatModeComponent>() : nullptr;
		MatchFlowControllerComponent* matchFlow = m_owner ? m_owner->GetComponent<MatchFlowControllerComponent>() : nullptr;
		Actor* player = ResolveControlledPlayerActor(combat, *ctx);

		// Determine the currently locked target from either LockOnCameraMode or the active actor's FactionComponent
		// so Soul Slingshot landings can preserve the player's target lock across vessels.
		ActorID lockedTargetID = INVALID_ACTOR_ID;
		if (CameraController* camera = ResolveActiveCamera(combat, *ctx))
		{
			if (auto* lockOn = dynamic_cast<LockOnCameraMode*>(camera->GetCurrentCameraMode()))
			{
				lockedTargetID = lockOn->GetTargetID();
			}
		}
		if (lockedTargetID == INVALID_ACTOR_ID && player != nullptr)
		{
			if (const auto* playerFaction = player->GetComponent<FactionComponent>())
			{
				if (playerFaction->IsLockedOn() && playerFaction->GetTargetID() != INVALID_ACTOR_ID)
				{
					lockedTargetID = playerFaction->GetTargetID();
				}
			}
		}

		const SlingshotVisualState prevSlingshotVis = m_possessionSystem.GetVisualState();
		const bool prevHadRegTarget = m_possessionSystem.HasRegisteredTargetVessel(actorManager, player);
		bool slingCompletedThisFrame = false;
		bool possessedOrAttunedThisFrame = false;
		float slingFlightDist = 0.0f;

		PossessionCallbacks callbacks;
		callbacks.onSlingshotPhaseChanged = [&](SlingshotPhase newPhase)
		{
			CameraController* camera = ResolveActiveCamera(combat, *ctx);
			if (!camera) return;

			if (newPhase == SlingshotPhase::Aiming || newPhase == SlingshotPhase::InFlight || newPhase == SlingshotPhase::Intercepted)
			{
				if (camera->GetCurrentCameraType() != CameraType::Transit)
				{
					camera->SetBlendDuration(0.14f);
					camera->RequestPush(CameraType::Transit);
					camera->ApplyRequest();
				}
				SyncTransitCamera(*ctx);
			}
			else if (newPhase == SlingshotPhase::None)
			{
				if (camera->GetCurrentCameraType() == CameraType::Transit)
				{
					camera->SetBlendDuration(0.18f);
					camera->RequestPop(CameraType::Transit);
					camera->ApplyRequest();
				}
			}
		};

		callbacks.onVesselPossessed = [&](Actor* possessedVessel, bool preserveLockOn, ActorID savedLockTargetID, bool /*wasNearMiss*/)
		{
			if (!possessedVessel) return;
			possessedOrAttunedThisFrame = true;
			if (prevSlingshotVis.phase == SlingshotPhase::InFlight)
			{
				slingCompletedThisFrame = true;
				slingFlightDist = DirectX::SimpleMath::Vector3::Distance(prevSlingshotVis.startPos, prevSlingshotVis.endPos);
			}
			if (combat != nullptr)
			{
				combat->SetPlayerActorID(possessedVessel->GetID());
			}
			ctx->activeViewerActorID = possessedVessel->GetID();

			if (CameraController* camera = ResolveActiveCamera(combat, *ctx))
			{
				// Capture the bullet-cam pose so landing smoothly whip-blends into Lock-On instead of hard-cutting.
				const CameraData prevCamSnap = camera->GetCameraData();
				if (combat != nullptr)
				{
					combat->SetupCameraModes(*ctx, camera, possessedVessel->GetComponent<SkinnedModelComponent>());
				}

				ActorID desiredLockID = savedLockTargetID;
				if (desiredLockID == INVALID_ACTOR_ID && preserveLockOn && combat != nullptr)
				{
					if (Actor* enemy = combat->GetEnemyActor(actorManager))
					{
						desiredLockID = enemy->GetID();
					}
				}
				if (desiredLockID != INVALID_ACTOR_ID && actorManager.GetActor(desiredLockID) != nullptr)
				{
					camera->RequestSwitch(CameraType::LockOn);
					camera->ApplyRequest();
					if (auto* lockOn = dynamic_cast<LockOnCameraMode*>(camera->GetCurrentCameraMode()))
					{
						lockOn->SetTargetID(desiredLockID);
						lockOn->SnapOrbitBehindOwner();
					}
				}
				else
				{
					camera->RequestSwitch(CameraType::Spring);
					camera->ApplyRequest();
				}
				camera->StartBlendFromSnapshot(prevCamSnap, 0.22f);
				if (ctx->isGameViewFocused || (combat != nullptr && combat->IsGameViewFocused()))
				{
					camera->UpdateMouseMode();
				}
			}
		};

		callbacks.onSoulGameOver = [&]()
		{
			if (matchFlow != nullptr)
			{
				matchFlow->HandleSoulGameOver(*ctx);
			}
		};

		const bool inGameplay = ctx->isPlaying && !ctx->isSimulationPaused &&
			(matchFlow == nullptr || (matchFlow->GetFlowState() == GameFlowState::Gameplay && !matchFlow->IsMatchEnded()));

		m_possessionSystem.UpdatePossessionInput(
			*ctx,
			actorManager,
			player,
			inGameplay,
			rawDt,
			worldDt,
			lockedTargetID,
			callbacks
		);
		ctx->worldTimeScale = m_possessionSystem.GetWorldTimeScale();

		// Sync live Soul Sling HUD indicator state (ready, cooldown, aiming tension, line threat, zero-stamina alert).
		Actor* activePlayer = ResolveControlledPlayerActor(combat, *ctx);
		const auto* activeBB = activePlayer ? activePlayer->GetComponent<CombatBlackBoard>() : nullptr;
		const bool isStaminaLocked = (activeBB != nullptr && activeBB->IsMovementStaminaLocked());
		const bool hasRegTarget = m_possessionSystem.HasRegisteredTargetVessel(actorManager, activePlayer);
		const SlingshotVisualState& vis = m_possessionSystem.GetVisualState();

		// Drive dynamic Hold-Q slow-mo / flight / danger-vignette overlay; live Ghost roam is handled directly by the actor's PostProcessVolumeComponent.
		const float slowMoFactor = std::clamp((1.0f - m_possessionSystem.GetWorldTimeScale()) / 0.75f, 0.0f, 1.0f);
		const bool isLiveGhost = m_possessionSystem.IsGhost() || (activePlayer != nullptr && CombatModeComponent::IsActorGhostMode(activePlayer));
		const auto* activeViewerVolume = activePlayer ? activePlayer->GetComponent<PostProcessVolumeComponent>() : nullptr;
		const bool activeViewerDrivesOwnVolume = (activeViewerVolume != nullptr && activeViewerVolume->GetActivationScope() == PostProcessActivationScope::ActiveViewerOnly);
		const bool showDangerVignette = vis.isLineThreatened || vis.phase == SlingshotPhase::Intercepted;
		const bool showFlightBlur = (vis.phase == SlingshotPhase::InFlight || vis.phase == SlingshotPhase::Intercepted);
		const float fallbackGhostWeight = (isLiveGhost && !activeViewerDrivesOwnVolume) ? 0.48f : 0.0f;
		const float realmTargetWeight = inGameplay ? (std::max)(slowMoFactor, fallbackGhostWeight) : 0.0f;

		if (ctx->postProcessSystem != nullptr)
		{
			if (realmTargetWeight > 0.001f || (inGameplay && (showDangerVignette || showFlightBlur)))
			{
				// Reuse the authored viewer-scoped PostProcessVolumeComponent look from the scene so zero look values are hardcoded here.
				PostProcessSettings soulRealm;
				bool foundAuthoredLook = false;
				if (activeViewerVolume != nullptr)
				{
					soulRealm = activeViewerVolume->GetSettings();
					foundAuthoredLook = true;
				}
				else
				{
					for (const auto& [actorId, actorPtr] : actorManager.GetAllActors())
					{
						if (!actorPtr) continue;
						if (const auto* vol = actorPtr->GetComponent<PostProcessVolumeComponent>())
						{
							if (vol->GetActivationScope() == PostProcessActivationScope::ActiveViewerOnly)
							{
								soulRealm = vol->GetSettings();
								foundAuthoredLook = true;
								break;
							}
						}
					}
				}
				if (!foundAuthoredLook)
				{
					soulRealm.ApplyPreset(PostProcessPreset::SoulRealm);
				}

				soulRealm.enableVignette = true;
				soulRealm.vignetteSmoothness = 0.62f;
				if (showDangerVignette)
				{
					soulRealm.vignetteIntensity = 0.56f;
					soulRealm.vignetteColor = DirectX::SimpleMath::Vector3(0.46f, 0.03f, 0.06f);
				}
				soulRealm.enableRadialBlur = showFlightBlur;
				soulRealm.radialBlurStrength = showFlightBlur ? 0.045f : 0.0f;
				const float effectiveWeight = (std::max)(realmTargetWeight, showDangerVignette ? 0.55f : 0.0f);
				ctx->postProcessSystem->SetRuntimeOverride(effectiveWeight, soulRealm);
			}
			else
			{
				ctx->postProcessSystem->ClearRuntimeOverride();
			}
		}

		// Publish Soul Sling runtime state into PossessionSystem so any UIComponent IconSlot bound to "Ability.SoulSling" pulls it automatically.
		const float cdRem = m_possessionSystem.GetSwapCooldownRemaining();
		const float cdMax = m_possessionSystem.GetBaseSwapCooldown();
		const bool isActiveSling = (vis.phase == SlingshotPhase::Aiming || vis.phase == SlingshotPhase::InFlight);
		const bool isReady = hasRegTarget && (cdRem <= 0.01f) && (vis.phase == SlingshotPhase::None);
		const bool isDanger = (isActiveSling && vis.isLineThreatened) || vis.phase == SlingshotPhase::Intercepted;
		const float aimRemBar = (vis.phase == SlingshotPhase::Aiming) ? (1.0f - vis.aimTensionRatio) : 0.0f;
		const std::string statusTag = (isReady && isStaminaLocked) ? "SLING" : "";

		UISlotBindingState slingHudState;
		slingHudState.hasEntry = true;
		slingHudState.isReady = isReady;
		slingHudState.isActive = isActiveSling;
		slingHudState.isAlerting = isStaminaLocked;
		slingHudState.isDanger = isDanger;
		slingHudState.cooldownRemaining = cdRem;
		slingHudState.cooldownMax = cdMax;
		slingHudState.progressBarRatio = aimRemBar;
		slingHudState.statusLabel = statusTag;
		PossessionSystem::PublishAbilityHudState(slingHudState);

		for (UIComponent* uiComp : actorManager.GetActiveComponents<UIComponent>())
		{
			if (uiComp != nullptr)
			{
				uiComp->SetPulseTime(m_tetherPulseTime);
			}
		}

		// Feed generic runtime observations into any ContextualHintComponent for non-blocking Soul-Whisper prompts.
		const auto hintComponents = actorManager.GetActiveComponents<ContextualHintComponent>();
		if (!hintComponents.empty())
		{
			HintObservationContext hintCtx;
			hintCtx.isGameplayActive = inGameplay;
			hintCtx.isGhost = isLiveGhost;
			hintCtx.hasRegisteredTargetVessel = hasRegTarget;
			hintCtx.isStaminaLocked = isStaminaLocked;
			hintCtx.isSlingshotActive = isActiveSling;
			hintCtx.justCompletedSling = slingCompletedThisFrame;
			hintCtx.justPossessedOrAttuned = possessedOrAttunedThisFrame || (!prevHadRegTarget && hasRegTarget);
			hintCtx.lastSlingDistance = slingFlightDist;
			hintCtx.observedActorID = activePlayer ? activePlayer->GetID() : INVALID_ACTOR_ID;

			// Compute world torso center for any nearby possessable vessel so the clean center dot renders over it.
			const ActorID nearbyVesselID = m_possessionSystem.GetTargetVesselID();
			if (vis.phase == SlingshotPhase::None && !m_possessionSystem.IsDying() && nearbyVesselID != INVALID_ACTOR_ID)
			{
				if (Actor* nearbyVessel = actorManager.GetActor(nearbyVesselID))
				{
					if (const auto* vt = nearbyVessel->GetComponent<TransformComponent>())
					{
						DirectX::SimpleMath::Vector3 centerOffset(0.0f, 9.5f, 0.0f);
						if (const auto* vf = nearbyVessel->GetComponent<FactionComponent>())
						{
							const DirectX::SimpleMath::Vector3 lockOff = vf->GetLockOnOffset();
							if (lockOff.LengthSquared() > 0.01f) centerOffset = lockOff;
						}
						hintCtx.hasNearbyPossessTarget = true;
						hintCtx.nearbyPossessWorldPos = vt->GetPosition() + centerOffset;
						if (const auto* vp = nearbyVessel->GetComponent<PossessableComponent>())
						{
							hintCtx.nearbyPossessIsRegistered = vp->IsRegistered() || vp->IsOccupied();
						}
					}
				}
			}

			if (activePlayer != nullptr)
			{
				const auto* activeFaction = activePlayer->GetComponent<FactionComponent>();
				if (activeFaction != nullptr)
				{
					hintCtx.isLockedOn = activeFaction->IsLockedOn();
					const ActorID lockedEnemyID = activeFaction->GetTargetID();
					if (hintCtx.isLockedOn && lockedEnemyID != INVALID_ACTOR_ID)
					{
						if (Actor* lockedEnemy = actorManager.GetActor(lockedEnemyID))
						{
							const auto* eh = lockedEnemy->GetComponent<HealthComponent>();
							if (!eh || !eh->isDead())
							{
								if (const auto* et = lockedEnemy->GetComponent<TransformComponent>())
								{
									DirectX::SimpleMath::Vector3 lockOff(0.0f, 10.0f, 0.0f);
									if (const auto* ef = lockedEnemy->GetComponent<FactionComponent>())
									{
										const DirectX::SimpleMath::Vector3 fOff = ef->GetLockOnOffset();
										if (fOff.LengthSquared() > 0.01f) lockOff = fOff;
									}
									hintCtx.hasLockedTarget = true;
									hintCtx.lockedTargetWorldPos = et->GetPosition() + lockOff;
								}
							}
						}
					}
				}
				if (const auto* activeLoadout = activePlayer->GetComponent<EquipmentLoadoutComponent>())
				{
					const LoadoutChannel* spellCh = activeLoadout->FindChannel("Spells");
					hintCtx.hasSpellChannel = (spellCh != nullptr && !spellCh->entries.empty());
				}
				if (const auto* activeHealth = activePlayer->GetComponent<HealthComponent>())
				{
					hintCtx.activeHealthRatio = (activeHealth->GetMaxHealth() > 0.0f)
						? (activeHealth->GetCurrentHealth() / activeHealth->GetMaxHealth())
						: 1.0f;
				}
				if (const auto* playerTransform = activePlayer->GetComponent<TransformComponent>())
				{
					// Detect active combat generically by checking if any awake hostile actor is within engagement range.
					const DirectX::SimpleMath::Vector3 pPos = playerTransform->GetPosition();
					constexpr float kCombatRangeSq = 60.0f * 60.0f;
					for (const auto& pair : actorManager.GetAllActors())
					{
						Actor* cand = pair.second.get();
						if (!cand || cand == activePlayer || !cand->IsActive()) continue;
						const auto* f = cand->GetComponent<FactionComponent>();
						if (!f) continue;
						const bool isHostile = (activeFaction != nullptr)
							? activeFaction->IsHostileTo(f)
							: ((f->GetFactionMask() & 2u) != 0u);
						if (!isHostile) continue;
						const auto* h = cand->GetComponent<HealthComponent>();
						if (h && h->isDead()) continue;
						const auto* enc = cand->GetComponent<EncounterTriggerComponent>();
						if (enc && enc->IsEncounterDormant()) continue;
						if (const auto* t = cand->GetComponent<TransformComponent>())
						{
							if (DirectX::SimpleMath::Vector3::DistanceSquared(pPos, t->GetPosition()) <= kCombatRangeSq)
							{
								hintCtx.isInCombat = true;
								break;
							}
						}
					}
				}
			}

			for (ContextualHintComponent* hintComp : hintComponents)
			{
				if (hintComp != nullptr)
				{
					hintComp->UpdateObservation(hintCtx);
				}
			}
		}

		SyncTransitCamera(*ctx);
		QueueSoulTetherVisuals(*ctx);
	}

	void PossessionControllerComponent::LateUpdate(float /*deltaTime*/)
	{
		if (GameContext* ctx = GetGameContext())
		{
			if (ctx->isPlaying && !ctx->isSimulationPaused)
			{
				SyncTransitCamera(*ctx);
			}
		}
	}

	void PossessionControllerComponent::SyncTransitCamera(GameContext& gameContext)
	{
		CombatModeComponent* combat = m_owner ? m_owner->GetComponent<CombatModeComponent>() : nullptr;
		CameraController* camera = ResolveActiveCamera(combat, gameContext);
		if (!camera) return;
		auto* transitCam = dynamic_cast<TransitCameraMode*>(camera->GetCurrentCameraMode());
		if (!transitCam) return;

		const SlingshotVisualState& vis = m_possessionSystem.GetVisualState();
		if (vis.phase == SlingshotPhase::Aiming)
		{
			transitCam->SetPhase(TransitCameraPhase::Aim);
		}
		else if (vis.phase == SlingshotPhase::InFlight)
		{
			transitCam->SetPhase(TransitCameraPhase::Flight);
		}
		else if (vis.phase == SlingshotPhase::Intercepted)
		{
			transitCam->SetPhase(TransitCameraPhase::Intercept);
		}
		transitCam->SetFramingAnchors(vis.startPos, vis.endPos, vis.soulPos, vis.flightDir, vis.soulActorID);
		transitCam->SetThreatFocus(vis.hasThreat, vis.threatPos);
		transitCam->SetAimTensionRatio(vis.aimTensionRatio);
		transitCam->SetInterceptPoint(vis.interceptPos);
	}

	void PossessionControllerComponent::QueueSoulTetherVisuals(GameContext& gameContext)
	{
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		CombatModeComponent* combat = m_owner ? m_owner->GetComponent<CombatModeComponent>() : nullptr;

		auto clearLastRibbon = [&]()
		{
			if (m_lastTetherVfxActorID != INVALID_ACTOR_ID)
			{
				if (Actor* prev = actorManager.GetActor(m_lastTetherVfxActorID))
				{
					if (auto* prevParticle = prev->GetComponent<ParticleComponent>())
					{
						prevParticle->ClearArcRibbon();
					}
				}
				m_lastTetherVfxActorID = INVALID_ACTOR_ID;
			}
		};

		const SlingshotVisualState& vis = m_possessionSystem.GetVisualState();
		if (vis.phase != SlingshotPhase::Aiming && vis.phase != SlingshotPhase::InFlight)
		{
			clearLastRibbon();
			return;
		}

		// Only attach the ribbon to an active, visible actor so hidden standby Ghosts never swallow the draw call.
		Actor* vfxOwner = actorManager.GetActor(vis.soulActorID);
		if (!vfxOwner || !vfxOwner->IsActive() || !vfxOwner->IsVisible())
		{
			vfxOwner = ResolveControlledPlayerActor(combat, gameContext);
		}
		if (!vfxOwner || !vfxOwner->IsActive() || !vfxOwner->IsVisible())
		{
			clearLastRibbon();
			return;
		}
		if (m_lastTetherVfxActorID != vfxOwner->GetID())
		{
			clearLastRibbon();
			m_lastTetherVfxActorID = vfxOwner->GetID();
		}

		auto* particleComp = vfxOwner->GetComponent<ParticleComponent>();
		if (!particleComp)
		{
			particleComp = vfxOwner->AddComponent<ParticleComponent>(&actorManager);
		}
		if (!particleComp) return;

		const DirectX::SimpleMath::Vector3 arcStart = (vis.phase == SlingshotPhase::InFlight) ? vis.soulPos : vis.startPos;
		const DirectX::SimpleMath::Vector3 arcEnd = vis.endPos;
		float configuredAimLift = 5.5f;
		if (Actor* srcVessel = actorManager.GetActor(vis.sourceVesselID))
		{
			if (const auto* p = srcVessel->GetComponent<PossessableComponent>())
			{
				configuredAimLift = p->GetTetherArcLift();
			}
		}
		const float arcLift = (vis.phase == SlingshotPhase::Aiming) ? configuredAimLift : (configuredAimLift * 0.45f);
		const float ribbonWidth = (vis.phase == SlingshotPhase::Aiming)
			? (0.55f + 0.35f * vis.aimTensionRatio)
			: 0.70f;
		const float emissiveMult = 1.0f + 0.65f * vis.aimTensionRatio;

		static constexpr char kSoulSlingVFXPath[] = "Resources/Data/VFX/SoulSlingVFX.json";
		const float flash = 0.55f + 0.45f * std::sin(m_tetherPulseTime * 22.0f);
		const DirectX::SimpleMath::Vector4 dangerCore(1.0f, 0.35f * flash, 0.25f * flash, 1.0f);
		const DirectX::SimpleMath::Vector4 dangerEdge(1.0f, 0.08f, 0.08f, 0.95f);
		const DirectX::SimpleMath::Vector4* corePtr = vis.isLineThreatened ? &dangerCore : nullptr;
		const DirectX::SimpleMath::Vector4* edgePtr = vis.isLineThreatened ? &dangerEdge : nullptr;

		particleComp->QueueArcRibbon(arcStart, arcEnd, arcLift, ribbonWidth, 20, kSoulSlingVFXPath, corePtr, edgePtr, emissiveMult);

		if (m_tetherVfxEmitTimer <= 0.0f)
		{
			m_tetherVfxEmitTimer = 0.085f;
			particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulAnchor", arcStart, DirectX::SimpleMath::Vector3::UnitY, 1.0f, DirectX::SimpleMath::Vector3::Zero, edgePtr);
			particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulTarget", arcEnd, DirectX::SimpleMath::Vector3::UnitY, 1.0f, DirectX::SimpleMath::Vector3::Zero, edgePtr);
			if (vis.isLineThreatened && vis.hasThreat)
			{
				particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulThreat", vis.threatPos, DirectX::SimpleMath::Vector3::UnitY, 1.0f);
			}
		}
	}

	void PossessionControllerComponent::UpdatePlayerDeathTransition(GameContext& gameContext, Actor* dyingPlayer, Actor* enemyActor, float worldDt)
	{
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		CombatModeComponent* combat = m_owner ? m_owner->GetComponent<CombatModeComponent>() : nullptr;
		MatchFlowControllerComponent* matchFlow = m_owner ? m_owner->GetComponent<MatchFlowControllerComponent>() : nullptr;

		m_possessionSystem.UpdatePlayerDeathTransition(
			actorManager,
			dyingPlayer,
			enemyActor,
			worldDt,
			[&](Actor* ghost)
			{
				if (!ghost) return;
				if (combat != nullptr)
				{
					combat->SetPlayerActorID(ghost->GetID());
				}
				gameContext.activeViewerActorID = ghost->GetID();
				if (CameraController* camera = ResolveActiveCamera(combat, gameContext))
				{
					if (combat != nullptr)
					{
						combat->SetupCameraModes(gameContext, camera, ghost->GetComponent<SkinnedModelComponent>());
					}
					camera->RequestSwitch(CameraType::Spring);
					camera->ApplyRequest();
					if (gameContext.isGameViewFocused || (combat != nullptr && combat->IsGameViewFocused()))
					{
						camera->UpdateMouseMode();
					}
				}
			},
			[&]()
			{
				if (matchFlow != nullptr)
				{
					matchFlow->HandleSoulGameOver(gameContext);
				}
			}
		);
		gameContext.worldTimeScale = m_possessionSystem.GetWorldTimeScale();
	}

	void PossessionControllerComponent::EnsureSoulSlingHudAndHints(GameContext& gameContext)
	{
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		Actor* hudHost = m_owner;

		// Ensure a data-bound "Ability.SoulSling" IconSlot exists on the scene HUD canvas (auto-upgrades legacy unbound slots).
		bool hasSoulSlingSlot = false;
		for (UIComponent* uiComp : actorManager.GetActiveComponents<UIComponent>())
		{
			if (!uiComp) continue;
			for (UIElement& elem : uiComp->GetElements())
			{
				if (auto* icon = std::get_if<UIIconData>(&elem.data))
				{
					if (icon->bindingKey == "Ability.SoulSling")
					{
						hasSoulSlingSlot = true;
						break;
					}
					if (elem.layout.id == "SoulSling")
					{
						icon->bindingKey = "Ability.SoulSling";
						hasSoulSlingSlot = true;
						break;
					}
				}
			}
			if (hasSoulSlingSlot) break;
		}
		if (!hasSoulSlingSlot && hudHost != nullptr)
		{
			UIComponent* uiComp = hudHost->GetComponent<UIComponent>();
			if (!uiComp)
			{
				uiComp = hudHost->AddComponent<UIComponent>();
			}
			if (uiComp != nullptr)
			{
				uiComp->AddIconSlot("SoulSling", { 48.0f, 588.0f }, { 68.0f, 68.0f }, "Q", "", "Ability.SoulSling");
			}
			actorManager.InvalidateComponentCache();
		}

		// Ensure a ContextualHintComponent exists on the scene controller host so non-blocking Soul-Whisper prompts work out of the box.
		bool hasContextualHint = false;
		for (ContextualHintComponent* hintComp : actorManager.GetActiveComponents<ContextualHintComponent>())
		{
			if (hintComp != nullptr)
			{
				hintComp->ResetProgress();
				hasContextualHint = true;
			}
		}
		if (!hasContextualHint && hudHost != nullptr)
		{
			if (ContextualHintComponent* hintComp = hudHost->AddComponent<ContextualHintComponent>())
			{
				hintComp->Start();
			}
			actorManager.InvalidateComponentCache();
		}
	}

	nlohmann::json PossessionControllerComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["DeathAnimDuration"] = m_possessionSystem.GetDeathAnimDuration();
		return data;
	}

	void PossessionControllerComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		if (data.contains("DeathAnimDuration") && data["DeathAnimDuration"].is_number())
		{
			m_possessionSystem.SetDeathAnimDuration(data["DeathAnimDuration"].get<float>());
		}
	}

	void PossessionControllerComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
#if HEIN_WITH_EDITOR
		if (!ImGui::CollapsingHeader("Possession Controller", ImGuiTreeNodeFlags_DefaultOpen)) return;

		float deathAnimDuration = m_possessionSystem.GetDeathAnimDuration();
		if (ImGui::SliderFloat("Death Anim Duration (s)", &deathAnimDuration, 0.1f, 2.5f))
		{
			m_possessionSystem.SetDeathAnimDuration(deathAnimDuration);
		}

		ImGui::Separator();
		ImGui::Text("Ghost Mode: %s", m_possessionSystem.IsGhost() ? "Yes" : "No");
		ImGui::Text("Dying Transition: %s", m_possessionSystem.IsDying() ? "Yes" : "No");
		ImGui::Text("Slingshot Phase: %s", GetSlingshotPhaseLabel(m_possessionSystem.GetSlingshotPhase()));
		ImGui::Text("World Time Scale: %.2fx", m_possessionSystem.GetWorldTimeScale());
		ImGui::Text("Swap Cooldown: %.2fs / %.2fs", m_possessionSystem.GetSwapCooldownRemaining(), m_possessionSystem.GetBaseSwapCooldown());
		ImGui::Text("Nearby Target Vessel ID: %u", m_possessionSystem.GetTargetVesselID());
#endif
	}
}
