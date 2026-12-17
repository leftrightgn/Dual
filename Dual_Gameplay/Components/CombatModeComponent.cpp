#include "pch.h"
#include "CombatModeComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/DamageDealerComponent.h"
#include "Components/EncounterTriggerComponent.h"
#include "Components/FactionComponent.h"
#include "Components/GameFlowStateMachineComponent.h"
#include "Components/HealthComponent.h"
#include "Components/InteractableSpawnerComponent.h"
#include "Components/MatchFlowControllerComponent.h"
#include "Components/PhasedEncounterComponent.h"
#include "Components/PlayerInputComponent.h"
#include "Components/PossessableComponent.h"
#include "Components/PossessionControllerComponent.h"
#include "Components/ProjectileEmitterComponent.h"
#include "Components/ScenePortalComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Factory/ActorFactory.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/CinematicMode.h"
#include "../../External/Engine/Camera/DebugCameraMode.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Camera/ManualCameraMode.h"
#include "../../External/Engine/Camera/SpringCameraMode.h"
#include "../../External/Engine/Camera/TransitCameraMode.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/OBBColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/SphereColliderComponent.h"
#include "../../External/Engine/Components/ColliderComponent/TerrainColliderComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SkeletalColliderComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TerrainComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/Message/Messenger.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <vector>
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#include "../../External/Engine/ImGui/ImGuizmo.h"
#endif

namespace HEIN
{
	CombatModeComponent::CombatModeComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	CombatModeComponent::~CombatModeComponent()
	{
		::ClipCursor(nullptr);
		// Detach SpringCameraMode if this component is destroyed while the camera actor still lives so &m_targetPos never dangles.
		if (GameContext* ctx = GetGameContext())
		{
			if (ctx->actorManager && m_cameraID != INVALID_ACTOR_ID)
			{
				if (Actor* camActor = ctx->actorManager->GetActor(m_cameraID))
				{
					if (auto* cam = camActor->GetComponent<CameraController>())
					{
						cam->RegisterCamera(CameraType::Manual, []() { return std::make_unique<ManualCameraMode>(); });
						cam->RegisterCamera(CameraType::Debug, []() { return std::make_unique<DebugCameraMode>(); });
						if (cam->GetCurrentCameraType() == CameraType::Spring)
						{
							cam->SetFirstCamera(CameraType::Manual);
						}
						cam->ClearRegisteredCameras();
						cam->RegisterCamera(CameraType::Manual, []() { return std::make_unique<ManualCameraMode>(); });
						cam->RegisterCamera(CameraType::Debug, []() { return std::make_unique<DebugCameraMode>(); });
					}
				}
			}
		}
	}

	bool CombatModeComponent::IsActorGhostMode(Actor* actor)
	{
		if (!actor) return false;
		if (const auto* faction = actor->GetComponent<FactionComponent>())
		{
			if (!faction->IsTargetable() && faction->GetHostileMask() == 0u) return true;
		}
		return actor->GetActorType() == ActorType::Ghost;
	}

	void CombatModeComponent::Start()
	{
		m_playerID = INVALID_ACTOR_ID;
		m_enemyID = INVALID_ACTOR_ID;
		m_cameraID = INVALID_ACTOR_ID;
		m_isGameViewFocused = false;
		m_wasGameViewFocused = false;
		m_focusJustAcquired = false;
		m_needsPostStartFinalize = true;

		if (GameContext* ctx = GetGameContext())
		{
			PostSceneLoadInit(*ctx);
		}
	}

	void CombatModeComponent::Update(float deltaTime)
	{
		GameContext* ctx = GetGameContext();
		if (!ctx || !ctx->actorManager) return;
		ActorManager& actorManager = *ctx->actorManager;

		if (Actor* viewer = GetPlayerActor(actorManager))
		{
			ctx->activeViewerActorID = viewer->GetID();
		}
		else
		{
			ctx->activeViewerActorID = m_playerID;
		}

		// Editor hitbox debug cycle (F1) and debug defeat shortcut (F10).
		if (ctx->isEditorApplication)
		{
			if (InputManager::WasActionPressed(*ctx, InputAction::HitboxDebugToggle))
			{
				const int nextMode = (static_cast<int>(m_hitboxDebugScope) + 1) % 3;
				m_hitboxDebugScope = static_cast<HitboxDebugScope>(nextMode);
			}
#if defined(_DEBUG) && HEIN_WITH_EDITOR
			if (ImGui::IsKeyPressed(ImGuiKey_F10))
			{
				if (Actor* enemy = GetEnemyActor(actorManager))
				{
					if (auto* health = enemy->GetComponent<HealthComponent>())
					{
						health->SetCurrentHealth(0.0f);
					}
				}
			}
#endif
		}

		// Always sync cursor/focus even while paused so opening the Pause Menu unlocks the cursor immediately.
		UpdateViewportCursorAndFocus(*ctx);
		if (ctx->isSimulationPaused) return;

		UpdateTargetPosition(actorManager);
		RouteCameraAndPlayerInput(*ctx, ctx->rawDeltaTime);
		UpdateWorldGameplayDirectors(*ctx, deltaTime);
	}

	void CombatModeComponent::LateUpdate(float /*deltaTime*/)
	{
		GameContext* ctx = GetGameContext();
		if (!ctx || !ctx->actorManager) return;
		ActorManager& actorManager = *ctx->actorManager;

		if (m_needsPostStartFinalize)
		{
			FinalizePostStart(actorManager);
		}

		UpdateTargetPosition(actorManager);

		// Allow Editor Game View RMB/MMB/wheel camera orbit even while Play is stopped.
		if (!ctx->isPlaying && ctx->isEditorApplication && ctx->isEditorOverlayVisible)
		{
			RouteCameraAndPlayerInput(*ctx, ctx->rawDeltaTime);
			if (CameraController* cam = GetActiveCameraController(*ctx))
			{
				cam->Update(ctx->rawDeltaTime);
			}
		}
	}

	void CombatModeComponent::Draw(
		GameContext& gameContext,
		const DirectX::SimpleMath::Matrix& /*world*/,
		const DirectX::SimpleMath::Matrix& view,
		const DirectX::SimpleMath::Matrix& proj
	)
	{
		if (!gameContext.actorManager || !gameContext.debugCollisionRenderer) return;
		ActorManager& actorManager = *gameContext.actorManager;

		if (m_hitboxDebugScope != HitboxDebugScope::Off || gameContext.showColliders || gameContext.isSceneViewPass)
		{
			if (m_owner)
			{
				if (auto* flowComp = m_owner->GetComponent<GameFlowStateMachineComponent>())
				{
					if (flowComp->IsDrawDebugTriggerRange())
					{
						flowComp->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
					}
				}
			}
		}

		if (gameContext.isSceneViewPass || m_hitboxDebugScope == HitboxDebugScope::Off) return;

		const bool prevShowColliders = gameContext.showColliders;
		gameContext.showColliders = true;

		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor || !actor->IsActive()) continue;

			if (m_hitboxDebugScope == HitboxDebugScope::ActiveAttacksOnly)
			{
				auto* dealer = actor->GetComponent<DamageDealerComponent>();
				if (!dealer || !dealer->IsActive()) continue;
			}

			if (auto* obb = actor->GetComponent<OBBColliderComponent>())
			{
				obb->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
			}
			if (auto* cap = actor->GetComponent<CapsuleColliderComponent>())
			{
				cap->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
			}
			if (auto* sph = actor->GetComponent<SphereColliderComponent>())
			{
				sph->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
			}
			if (auto* aabb = actor->GetComponent<AABBColliderComponent>())
			{
				if (m_hitboxDebugScope == HitboxDebugScope::AllColliders)
				{
					aabb->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
				}
			}
			if (auto* skel = actor->GetComponent<SkeletalColliderComponent>())
			{
				skel->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, proj);
			}
		}

		gameContext.showColliders = prevShowColliders;
	}

	void CombatModeComponent::Draw2D(GameContext& gameContext)
	{
#if HEIN_WITH_EDITOR
		if (!gameContext.showUI || gameContext.isSceneViewPass || m_hitboxDebugScope == HitboxDebugScope::Off) return;
		if (gameContext.isEditorOverlayVisible && gameContext.viewportLayout == EditorViewportLayout::SceneViewOnly) return;
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;

		const D3D11_VIEWPORT& vp = gameContext.gameViewport;
		const float vpW = (vp.Width > 1.0f) ? vp.Width : 1280.0f;
		const float vpH = (vp.Height > 1.0f) ? vp.Height : 720.0f;
		const float uiScale = std::min(vpW / 1280.0f, vpH / 720.0f);
		ImGui::SetNextWindowPos(ImVec2(vp.TopLeftX + 24.0f, vp.TopLeftY + 24.0f), ImGuiCond_Always);

		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoBackground |
			ImGuiWindowFlags_NoInputs;
		if (ImGui::Begin("HitboxDebugBadge", nullptr, flags))
		{
			ImGui::SetWindowFontScale(std::max(0.5f, 1.3f * uiScale));
			if (m_hitboxDebugScope == HitboxDebugScope::ActiveAttacksOnly)
			{
				ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.0f, 0.95f), "[F1] Hitbox Scope: ACTIVE ATTACKS ONLY");
			}
			else if (m_hitboxDebugScope == HitboxDebugScope::AllColliders)
			{
				ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 0.95f), "[F1] Hitbox Scope: ALL COLLIDERS");
			}

			bool displayedEncounter = false;
			if (Actor* player = GetPlayerActor(actorManager))
			{
				if (auto* pTrans = player->GetComponent<TransformComponent>())
				{
					float minDistance = 1e9f;
					EncounterTriggerComponent* bestEnc = nullptr;
					std::wstring actorName;

					for (const auto& pair : actorManager.GetAllActors())
					{
						Actor* actor = pair.second.get();
						if (!actor || !actor->IsActive()) continue;
						if (auto* enc = actor->GetComponent<EncounterTriggerComponent>())
						{
							if (auto* aTrans = actor->GetComponent<TransformComponent>())
							{
								DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - aTrans->GetPosition();
								diff.y = 0.0f;
								const float dist = diff.Length();
								if (dist < minDistance)
								{
									minDistance = dist;
									bestEnc = enc;
									actorName = actor->GetTag();
								}
							}
						}
					}

					if (bestEnc != nullptr)
					{
						displayedEncounter = true;
						const float triggerDist = bestEnc->GetTriggerDistance();
						const bool inRange = (minDistance <= triggerDist);
						const ImVec4 color = bestEnc->HasTriggered()
							? ImVec4(0.7f, 0.7f, 0.7f, 0.85f)
							: (inRange ? ImVec4(1.0f, 0.35f, 0.35f, 0.95f) : ImVec4(0.25f, 0.9f, 1.0f, 0.95f));
						const std::string nameStr = StringUtils::ToString(actorName);
						ImGui::TextColored(
							color,
							"Encounter [%s]: Range %.1fm | LockOn %.1fm | Dist: %.1fm [%s]",
							nameStr.c_str(),
							triggerDist,
							bestEnc->GetLockOnDistance(),
							minDistance,
							bestEnc->HasTriggered() ? "TRIGGERED" : (inRange ? "IN RANGE" : "OUT OF RANGE")
						);
					}
				}
			}

			if (!displayedEncounter && m_owner)
			{
				if (auto* flowComp = m_owner->GetComponent<GameFlowStateMachineComponent>())
				{
					if (flowComp->IsIntroCinematicEnabled())
					{
						const float triggerDist = flowComp->GetBossIntroTriggerDistance();
						float currentDist = -1.0f;
						if (Actor* player = GetPlayerActor(actorManager))
						{
							if (Actor* enemy = GetEnemyActor(actorManager))
							{
								auto* pTrans = player->GetComponent<TransformComponent>();
								auto* eTrans = enemy->GetComponent<TransformComponent>();
								if (pTrans && eTrans)
								{
									DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - eTrans->GetPosition();
									diff.y = 0.0f;
									currentDist = diff.Length();
								}
							}
						}

						if (currentDist >= 0.0f)
						{
							if (!flowComp->HasPlayedIntro())
							{
								const bool inRange = (currentDist <= triggerDist);
								const ImVec4 color = inRange ? ImVec4(1.0f, 0.35f, 0.35f, 0.95f) : ImVec4(0.25f, 0.9f, 1.0f, 0.95f);
								ImGui::TextColored(
									color,
									"Intro Encounter Range: %.1fm | Current Dist: %.1fm [%s]",
									triggerDist,
									currentDist,
									inRange ? "IN RANGE" : "OUT OF RANGE"
								);
							}
							else
							{
								ImGui::TextColored(
									ImVec4(0.7f, 0.7f, 0.7f, 0.85f),
									"Intro Encounter Range: %.1fm | Current Dist: %.1fm [COMPLETED]",
									triggerDist,
									currentDist
								);
							}
						}
					}
				}
			}

			ImGui::End();
		}
#else
		(void)gameContext;
#endif
	}

	void CombatModeComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
#if HEIN_WITH_EDITOR
		if (!ImGui::CollapsingHeader("Combat Mode Controller", ImGuiTreeNodeFlags_DefaultOpen)) return;
		ImGui::Checkbox("Trigger Victory When All Hostiles Die", &m_triggerVictoryWhenAllHostilesDie);
		ImGui::Text("Active Player Actor ID: %u", m_playerID);
		ImGui::Text("Primary Enemy Actor ID: %u", m_enemyID);
		ImGui::Text("Active Camera Actor ID: %u", m_cameraID);
		ImGui::Text("Game View Focused: %s", m_isGameViewFocused ? "Yes" : "No");
		int scopeIdx = static_cast<int>(m_hitboxDebugScope);
		const char* scopeLabels[] = { "Off", "Active Attacks Only", "All Colliders" };
		if (ImGui::Combo("Hitbox Debug Scope [F1]", &scopeIdx, scopeLabels, 3))
		{
			m_hitboxDebugScope = static_cast<HitboxDebugScope>(scopeIdx);
		}
#endif
	}

	nlohmann::json CombatModeComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["TriggerVictoryWhenAllHostilesDie"] = m_triggerVictoryWhenAllHostilesDie;
		return data;
	}

	void CombatModeComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		if (data.contains("TriggerVictoryWhenAllHostilesDie"))
		{
			m_triggerVictoryWhenAllHostilesDie = data["TriggerVictoryWhenAllHostilesDie"].get<bool>();
		}
	}

	Actor* CombatModeComponent::GetPlayerActor(ActorManager& actorManager)
	{
		PossessionControllerComponent* possession = m_owner ? m_owner->GetComponent<PossessionControllerComponent>() : nullptr;
		const bool isGhostState = possession && possession->IsGhost();

		Actor* player = actorManager.GetActor(m_playerID);
		if (player)
		{
			const auto* faction = player->GetComponent<FactionComponent>();
			const bool isPlayerFaction = (faction && (faction->GetFactionMask() & 1u) != 0u && faction->IsTargetable());
			if (isGhostState || isPlayerFaction || player->GetComponent<PlayerInputComponent>())
			{
				return player;
			}
		}

		// Prefer an explicitly authored starting Player actor before Ghost or generic vessel fallbacks.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* cand = pair.second.get();
			if (!cand || IsActorGhostMode(cand) || cand->GetComponent<BehaviourTreeComponent>()) continue;
			if (cand->GetActorType() == ActorType::Player)
			{
				m_playerID = pair.first;
				return cand;
			}
		}

		// If no physical ActorType::Player is authored, allow starting directly in Soul Form via an authored Ghost actor.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* cand = pair.second.get();
			if (!cand || !IsActorGhostMode(cand) || cand->GetComponent<BehaviourTreeComponent>()) continue;
			if (cand->GetComponent<PlayerInputComponent>())
			{
				m_playerID = pair.first;
				return cand;
			}
		}

		// Prefer an active, targetable actor configured with faction bit 0 (Player/Ally).
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* cand = pair.second.get();
			if (!cand || IsActorGhostMode(cand) || cand->GetComponent<BehaviourTreeComponent>()) continue;
			if (const auto* faction = cand->GetComponent<FactionComponent>())
			{
				if ((faction->GetFactionMask() & 1u) != 0u && faction->IsTargetable())
				{
					m_playerID = pair.first;
					return cand;
				}
			}
		}

		// Fallback for legacy scenes: actor carrying enabled PlayerInputComponent.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* cand = pair.second.get();
			if (!cand || IsActorGhostMode(cand) || cand->GetComponent<BehaviourTreeComponent>()) continue;
			if (const auto* input = cand->GetComponent<PlayerInputComponent>())
			{
				if (input->IsInputEnabled())
				{
					m_playerID = pair.first;
					return cand;
				}
			}
		}

		// Fallback: select the first possessable non-hostile vessel as starting body.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* cand = pair.second.get();
			if (!cand || IsActorGhostMode(cand) || cand->GetComponent<BehaviourTreeComponent>()) continue;
			if (cand->GetComponent<PossessableComponent>())
			{
				m_playerID = pair.first;
				return cand;
			}
		}

		return nullptr;
	}

	Actor* CombatModeComponent::GetEnemyActor(ActorManager& actorManager)
	{
		Actor* enemy = actorManager.GetActor(m_enemyID);
		if (!enemy)
		{
			// Prefer an actor carrying EncounterTriggerComponent so road minions never hijack boss flow.
			Actor* fallbackHostile = nullptr;
			ActorID fallbackID = INVALID_ACTOR_ID;
			for (const auto& pair : actorManager.GetAllActors())
			{
				Actor* cand = pair.second.get();
				if (!cand) continue;
				if (cand->GetComponent<EncounterTriggerComponent>())
				{
					enemy = cand;
					m_enemyID = pair.first;
					break;
				}
				if (!fallbackHostile)
				{
					const auto* faction = cand->GetComponent<FactionComponent>();
					const bool isOpposingFaction = (faction && (faction->GetFactionMask() & 2u) != 0u);
					if (isOpposingFaction || cand->GetComponent<BehaviourTreeComponent>())
					{
						fallbackHostile = cand;
						fallbackID = pair.first;
					}
				}
			}
			if (!enemy && fallbackHostile)
			{
				enemy = fallbackHostile;
				m_enemyID = fallbackID;
			}
		}
		return enemy;
	}

	CameraController* CombatModeComponent::GetActiveCameraController(GameContext& gameContext)
	{
		if (!gameContext.actorManager) return nullptr;
		ActorManager& actorManager = *gameContext.actorManager;

		if (Actor* cameraActor = actorManager.GetActor(m_cameraID))
		{
			if (auto* cam = cameraActor->GetComponent<CameraController>())
			{
				gameContext.mainCamera = cam;
				return cam;
			}
		}

		for (const auto& pair : actorManager.GetAllActors())
		{
			if (pair.second)
			{
				if (auto* cam = pair.second->GetComponent<CameraController>())
				{
					m_cameraID = pair.first;
					gameContext.mainCamera = cam;
					return cam;
				}
			}
		}

		gameContext.mainCamera = nullptr;
		return nullptr;
	}

	void CombatModeComponent::SetupCameraModes(
		GameContext& gameContext,
		CameraController* cameraComp,
		SkinnedModelComponent* playerModel
	)
	{
		if (!cameraComp || !gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		gameContext.mainCamera = cameraComp;

		Actor* player = GetPlayerActor(actorManager);
		if (player != nullptr)
		{
			if (auto* playerTransform = player->GetComponent<TransformComponent>())
			{
				const DirectX::SimpleMath::Vector3 playerPos = playerTransform->GetPosition();
				m_targetPos = playerPos + DirectX::SimpleMath::Vector3(0.0f, GameConstants::Camera::TargetHeadVerticalOffset, 0.0f);
				if (playerModel != nullptr)
				{
					playerModel->Update(0.0f);
					const DirectX::SimpleMath::Vector3 headPos = playerModel->GetBoneWorldPosition(
						HumanoidBone::HeadTop,
						playerTransform->GetWorldMatrix()
					);
					if (headPos != DirectX::SimpleMath::Vector3::Zero &&
						(headPos - playerPos).LengthSquared() <= GameConstants::Camera::MaxValidHeadDistanceSq)
					{
						m_targetPos = headPos;
					}
				}
			}

			cameraComp->ClearRegisteredCameras();
			cameraComp->RegisterCamera(
				CameraType::Spring,
				[this, &actorManager]()
				{
					return std::make_unique<SpringCameraMode>(&actorManager, m_playerID, &m_targetPos);
				}
			);
			cameraComp->RegisterCamera(
				CameraType::LockOn,
				[this, &actorManager]()
				{
					ActorID enemyId = m_enemyID;
					if (enemyId == INVALID_ACTOR_ID || actorManager.GetActor(enemyId) == nullptr)
					{
						if (Actor* enemy = GetEnemyActor(actorManager))
						{
							enemyId = enemy->GetID();
						}
					}
					ActorID playerId = m_playerID;
					if (playerId == INVALID_ACTOR_ID || actorManager.GetActor(playerId) == nullptr)
					{
						if (Actor* p = GetPlayerActor(actorManager))
						{
							playerId = p->GetID();
						}
					}
					return std::make_unique<LockOnCameraMode>(&actorManager, playerId, enemyId);
				}
			);
			cameraComp->RegisterCamera(
				CameraType::Transit,
				[&actorManager]()
				{
					return std::make_unique<TransitCameraMode>(&actorManager);
				}
			);
			cameraComp->RegisterCamera(
				CameraType::Cinematic,
				[this, &actorManager, cameraComp]()
				{
					auto cinematic = std::make_unique<CinematicMode>(&actorManager, m_enemyID, m_targetPos);
					if (cameraComp && cameraComp->HasSavedCinematicTracks())
					{
						cinematic->DeserializeTracks(cameraComp->GetSavedCinematicTracks());
					}
					else if (Actor* enemy = GetEnemyActor(actorManager))
					{
						if (Actor* p = GetPlayerActor(actorManager))
						{
							auto* eTrans = enemy->GetComponent<TransformComponent>();
							auto* pTrans = p->GetComponent<TransformComponent>();
							if (eTrans && pTrans)
							{
								float enemyHeight = 18.0f;
								if (const auto* col = enemy->GetComponent<CapsuleColliderComponent>())
								{
									enemyHeight = std::max(8.0f, col->GetHeight() + col->GetRadius() * 2.0f);
								}
								cinematic->GenerateActorRevealTrack("Boss_Intro", eTrans->GetPosition(), pTrans->GetPosition(), enemyHeight);
								cameraComp->SetSavedCinematicTracks(cinematic->SerializeTracks());
							}
						}
					}
					return cinematic;
				}
			);
		}

		const CameraType initialType = cameraComp->GetSavedCameraType().value_or(CameraType::Spring);
		cameraComp->SetFirstCamera(initialType);
	}

	void CombatModeComponent::PostSceneLoadInit(GameContext& gameContext)
	{
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		PossessionControllerComponent* possession = m_owner ? m_owner->GetComponent<PossessionControllerComponent>() : nullptr;

		std::vector<IComponent*> newlyAddedComponents;
		auto trackAdded = [&](IComponent* comp)
		{
			if (comp) newlyAddedComponents.push_back(comp);
		};

		// Reset health and invincibility across all loaded actors for a clean match start.
		for (const auto& pair : actorManager.GetAllActors())
		{
			if (Actor* actor = pair.second.get())
			{
				if (auto* health = actor->GetComponent<HealthComponent>())
				{
					health->SetCurrentHealth(health->GetMaxHealth());
					health->SetGameplayInvincible(false);
				}
			}
		}

		Actor* player = GetPlayerActor(actorManager);
		Actor* enemy = GetEnemyActor(actorManager);
		CameraController* camera = GetActiveCameraController(gameContext);

		if (player != nullptr)
		{
			const bool startsAsGhost = IsActorGhostMode(player);
			m_playerID = player->GetID();
			gameContext.activeViewerActorID = m_playerID;

			if (possession)
			{
				possession->GetPossessionSystem().ClearTransitionState();
				possession->GetPossessionSystem().SetGhostState(startsAsGhost);
			}

			auto* playerFaction = player->GetComponent<FactionComponent>();
			if (!playerFaction)
			{
				playerFaction = player->AddComponent<FactionComponent>();
				trackAdded(playerFaction);
			}
			playerFaction->SetFactionMask(1u);
			playerFaction->SetHostileMask(startsAsGhost ? 0u : 2u);
			playerFaction->SetTargetable(true);
			playerFaction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f));

			if (startsAsGhost)
			{
				player->SetActive(true);
				player->SetVisible(true);
				if (auto* model = player->GetComponent<SkinnedModelComponent>())
				{
					model->SetVisible(true);
					model->SetGhostMode(true);
				}
				if (auto* rb = player->GetComponent<RigidBodyComponent>())
				{
					rb->SetKinematic(false);
					rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
				}
				if (auto* anim = player->GetComponent<AnimatorComponent>())
				{
					if (anim->GetPoseSourceType() == PoseSourceType::MotionMatching)
					{
						anim->SetLocomotionDriven(true);
					}
				}
			}

			if (auto* input = player->GetComponent<PlayerInputComponent>())
			{
				input->SetInputEnabled(true);
			}

			if (auto* health = player->GetComponent<HealthComponent>())
			{
				if (startsAsGhost)
				{
					health->SetMaxHealth(1.0f);
					health->SetCurrentHealth(1.0f);
				}
				else
				{
					health->SetCurrentHealth(health->GetMaxHealth());
				}
				health->SetGameplayInvincible(false);
			}

			if (auto* possessable = player->GetComponent<PossessableComponent>())
			{
				possessable->SetOccupied(true);
				if (possession) possession->RegisterVessel(player);
				playerFaction->RemoveTargetLock(possessable);
			}
			if (auto* playerSm = player->GetComponent<CombatStateMachineComponent>())
			{
				playerSm->SetSimulationEnabled(!startsAsGhost);
			}
			if (auto* playerCm = player->GetComponent<CharacterMovementComponent>())
			{
				playerCm->SetMovementEnabled(true);
				if (startsAsGhost)
				{
					playerCm->SetAutoCrossfadeLocomotion(true);
					playerCm->SetAllowLockOnFacing(false);
				}
			}

			if (auto* uiComp = player->GetComponent<UIComponent>())
			{
				if (uiComp->GetHudVisibilityMode() == HudVisibilityMode::ActiveViewerOnly)
				{
					uiComp->SetVisible(true);
				}
			}

			// Put all non-player possessable vessels into dormant sleep mode until possessed.
			for (const auto& pair : actorManager.GetAllActors())
			{
				Actor* other = pair.second.get();
				if (!other || other == player) continue;
				if (auto* vPossessable = other->GetComponent<PossessableComponent>())
				{
					auto* vFaction = other->GetComponent<FactionComponent>();
					if (!vFaction)
					{
						vFaction = other->AddComponent<FactionComponent>();
						trackAdded(vFaction);
					}
					vFaction->SetFactionMask(1u);
					vFaction->SetHostileMask(2u);
					vFaction->SetTargetable(true);
					vFaction->AddTargetLock(vPossessable);
					vPossessable->SetOccupied(false);

					if (auto* vInput = other->GetComponent<PlayerInputComponent>())
					{
						vInput->SetInputEnabled(false);
					}
					if (auto* uiComp = other->GetComponent<UIComponent>())
					{
						if (uiComp->GetHudVisibilityMode() == HudVisibilityMode::ActiveViewerOnly)
						{
							uiComp->SetVisible(false);
						}
					}
					if (auto* animator = other->GetComponent<AnimatorComponent>())
					{
						animator->SetIKEnabled(false);
					}
					if (auto* rb = other->GetComponent<RigidBodyComponent>())
					{
						rb->SetKinematic(true);
						rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
					}
					if (auto* health = other->GetComponent<HealthComponent>())
					{
						health->SetGameplayInvincible(true);
					}
					if (auto* sm = other->GetComponent<CombatStateMachineComponent>())
					{
						sm->SetSimulationEnabled(false);
					}
					if (auto* cm = other->GetComponent<CharacterMovementComponent>())
					{
						cm->SetMovementEnabled(false);
					}
					vPossessable->ApplyDormantAnimation(0.0f);
				}
			}

			// Keep pre-placed standby Ghost actors inactive until ejected on vessel death.
			for (const auto& pair : actorManager.GetAllActors())
			{
				Actor* cand = pair.second.get();
				if (cand && cand != player && IsActorGhostMode(cand))
				{
					auto* gFaction = cand->GetComponent<FactionComponent>();
					if (!gFaction)
					{
						gFaction = cand->AddComponent<FactionComponent>();
						trackAdded(gFaction);
					}
					gFaction->SetFactionMask(1u);
					gFaction->SetHostileMask(0u);
					gFaction->SetTargetable(false);
					if (auto* model = cand->GetComponent<SkinnedModelComponent>())
					{
						model->SetGhostMode(true);
					}
					cand->SetActive(false);
					cand->SetVisible(false);
					if (auto* rb = cand->GetComponent<RigidBodyComponent>())
					{
						rb->SetKinematic(true);
						rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
					}
				}
			}

			auto* pbb = player->GetComponent<CombatBlackBoard>();
			if (!pbb)
			{
				pbb = player->AddComponent<CombatBlackBoard>();
				trackAdded(pbb);
			}
			if (!pbb->useMana)
			{
				pbb->hasGuardCapability = true;
				pbb->useStamina = true;
			}
			else if (!player->GetComponent<ProjectileEmitterComponent>())
			{
				trackAdded(player->AddComponent<ProjectileEmitterComponent>(&actorManager));
			}

			if (!player->GetComponent<PlayerInputComponent>())
			{
				trackAdded(player->AddComponent<PlayerInputComponent>(&actorManager));
			}
			if (!player->GetComponent<CharacterMovementComponent>())
			{
				trackAdded(player->AddComponent<CharacterMovementComponent>());
			}
			if (!player->GetComponent<ShockwaveEmitterComponent>())
			{
				trackAdded(player->AddComponent<ShockwaveEmitterComponent>(&actorManager));
			}
			if (!player->GetComponent<ParticleComponent>())
			{
				auto* pVFX = player->AddComponent<ParticleComponent>();
				pVFX->LoadAsset("Resources/Data/VFX/CombatImpact.json");
				trackAdded(pVFX);
			}
		}

		if (enemy != nullptr)
		{
			m_enemyID = enemy->GetID();
		}

		// Initialize every enemy / AI actor uniformly across the scene.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* candidate = pair.second.get();
			if (!candidate || candidate == player || candidate->GetComponent<PossessableComponent>()) continue;
			const auto* candidateBB = candidate->GetComponent<CombatBlackBoard>();
			const bool isEnemyActor =
				(candidate == enemy ||
				candidate->GetActorType() == ActorType::Enemy ||
				candidate->GetComponent<BehaviourTreeComponent>() != nullptr ||
				(candidateBB && candidateBB->UsesMultiParryStagger()));
			if (!isEnemyActor) continue;

			auto* enemyFaction = candidate->GetComponent<FactionComponent>();
			if (!enemyFaction)
			{
				enemyFaction = candidate->AddComponent<FactionComponent>();
				enemyFaction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f));
				trackAdded(enemyFaction);
			}
			if (enemyFaction->GetFactionMask() == 0u)
			{
				enemyFaction->SetFactionMask(2u);
				enemyFaction->SetHostileMask(1u);
			}
			enemyFaction->SetTargetable(true);

			if (auto* health = candidate->GetComponent<HealthComponent>())
			{
				health->SetCurrentHealth(health->GetMaxHealth());
				health->SetGameplayInvincible(false);
			}
			if (auto* rb = candidate->GetComponent<RigidBodyComponent>())
			{
				rb->SetKinematic(false);
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
			}
			if (auto* cm = candidate->GetComponent<CharacterMovementComponent>())
			{
				cm->ClearImpulse();
			}
			if (auto* combat = candidate->GetComponent<CombatStateMachineComponent>())
			{
				combat->ChangeState("Idle");
			}
			else if (auto* animator = candidate->GetComponent<AnimatorComponent>())
			{
				if (animator->HasAnimation("Idle"))
				{
					animator->ChangeAnimation("Idle");
				}
			}

			if (!candidate->GetComponent<CombatBlackBoard>())
			{
				trackAdded(candidate->AddComponent<CombatBlackBoard>());
			}
			if (auto* bt = candidate->GetComponent<BehaviourTreeComponent>())
			{
				if (auto* trans = candidate->GetComponent<TransformComponent>())
				{
					bt->m_spawnPosition = trans->GetPosition();
					bt->m_hasSetSpawnPosition = true;
				}
			}
			if (!candidate->GetComponent<CharacterMovementComponent>())
			{
				trackAdded(candidate->AddComponent<CharacterMovementComponent>());
			}
			if (!candidate->GetComponent<ShockwaveEmitterComponent>())
			{
				trackAdded(candidate->AddComponent<ShockwaveEmitterComponent>(&actorManager));
			}
			if (!candidate->GetComponent<ParticleComponent>())
			{
				auto* eVFX = candidate->AddComponent<ParticleComponent>();
				eVFX->LoadAsset("Resources/Data/VFX/CombatImpact.json");
				trackAdded(eVFX);
			}
			if (candidate->GetComponent<SkinnedModelComponent>())
			{
				auto* animator = candidate->GetComponent<AnimatorComponent>();
				if (!animator)
				{
					animator = candidate->AddComponent<AnimatorComponent>();
					trackAdded(animator);
				}
				if (animator) animator->SetEnableRootMotion(true);
			}
			if (player != nullptr)
			{
				ActorFactory::SetupEnemyAI(candidate, &actorManager, player->GetID());
			}
		}

		// Re-link socket attachments and child weapon ownership dynamically.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor) continue;
			if (auto* socketComp = actor->GetComponent<SocketAttachmentComponent>())
			{
				Actor* targetOwner = nullptr;
				if (!socketComp->GetOwnerTag().empty())
				{
					targetOwner = actorManager.GetActorByName(socketComp->GetOwnerTag());
				}
				if (!targetOwner && actor->GetParentID() != INVALID_ACTOR_ID)
				{
					targetOwner = actorManager.GetActor(actor->GetParentID());
				}
				if (!targetOwner && player != nullptr && !actor->GetComponent<BehaviourTreeComponent>())
				{
					targetOwner = player;
				}
				if (targetOwner != nullptr)
				{
					actor->SetOwnerID(targetOwner->GetID());
					socketComp->SetOwnerTag(targetOwner->GetTag());
					socketComp->Initialize(targetOwner->GetID(), socketComp->GetSocketName());
				}
			}
			else if (actor->GetParentID() != INVALID_ACTOR_ID)
			{
				actor->SetOwnerID(actor->GetParentID());
			}
		}

		// Link weapon DamageDealerComponents and ensure slash trails exist.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor || !actor->GetComponent<DamageDealerComponent>()) continue;
			if (actor->GetOwnerID() == INVALID_ACTOR_ID || actor->GetOwnerID() == actor->GetID())
			{
				if (actor->GetParentID() != INVALID_ACTOR_ID)
				{
					actor->SetOwnerID(actor->GetParentID());
				}
				else if (player != nullptr && !actor->GetComponent<BehaviourTreeComponent>())
				{
					actor->SetOwnerID(player->GetID());
				}
			}
			if (!actor->GetComponent<ParticleComponent>())
			{
				auto* trail = actor->AddComponent<ParticleComponent>(&actorManager);
				trail->LoadAsset("Resources/Data/VFX/GoldenSlashTrail.json");
				trail->AutoFitOffsetsFromWeapon();
				trackAdded(trail);
			}
		}

		// Ensure every TerrainComponent has a matching TerrainColliderComponent.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (actor && actor->GetComponent<TerrainComponent>() && !actor->GetComponent<TerrainColliderComponent>())
			{
				auto* tc = actor->AddComponent<TerrainColliderComponent>();
				tc->SetCollisionLayer(CollisionLayer::Layer_Environment | CollisionLayer::Layer_Ground);
				tc->SetCollisionMask(CollisionLayer::Layer_All);
				trackAdded(tc);
			}
		}

		// Ensure Ghost actors carry physics rigidbody and capsule collider for terrain collision.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* ghostActor = pair.second.get();
			if (!ghostActor || !IsActorGhostMode(ghostActor)) continue;
			if (!ghostActor->GetComponent<RigidBodyComponent>())
			{
				auto* rb = ghostActor->AddComponent<RigidBodyComponent>();
				rb->Initialize(GameConstants::Ghost::PhysicsMass, true, false);
				rb->SetNeedsInitialSnap(false);
				trackAdded(rb);
			}
			if (!ghostActor->GetComponent<CapsuleColliderComponent>())
			{
				auto* col = ghostActor->AddComponent<CapsuleColliderComponent>();
				col->Initialize(GameConstants::Ghost::ColliderRadius, GameConstants::Ghost::ColliderHeight);
				col->SetOffset(DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::ColliderVerticalOffset, 0.0f));
				col->SetTrigger(false);
				col->SetCollisionLayer(CollisionLayer::Layer_Player);
				col->SetCollisionMask(CollisionLayer::Layer_Environment | CollisionLayer::Layer_Ground | CollisionLayer::Layer_Wall);
				trackAdded(col);
			}
		}

		// Ensure GameManager and combat/button actors have default SoundComponent presets.
		if (m_owner)
		{
			if (!m_owner->GetComponent<GameFlowStateMachineComponent>())
			{
				trackAdded(m_owner->AddComponent<GameFlowStateMachineComponent>());
			}
			SoundComponent* bgmSound = m_owner->GetComponent<SoundComponent>();
			if (!bgmSound)
			{
				bgmSound = m_owner->AddComponent<SoundComponent>();
				trackAdded(bgmSound);
			}
			if (bgmSound->GetCues().empty())
			{
				bgmSound->ApplyPreset("BGM");
			}
		}

		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor) continue;
			if (actor->GetComponent<CombatStateMachineComponent>())
			{
				SoundComponent* combatSound = actor->GetComponent<SoundComponent>();
				if (!combatSound)
				{
					combatSound = actor->AddComponent<SoundComponent>();
					trackAdded(combatSound);
				}
				if (combatSound->GetCues().empty())
				{
					combatSound->ApplyPreset("CombatCharacter");
				}
			}
			if (auto* uiComp = actor->GetComponent<UIComponent>())
			{
				if (uiComp->HasButtonWidget())
				{
					SoundComponent* btnSound = actor->GetComponent<SoundComponent>();
					if (!btnSound)
					{
						btnSound = actor->AddComponent<SoundComponent>();
						trackAdded(btnSound);
					}
					if (btnSound->GetCues().empty())
					{
						btnSound->ApplyPreset("UIButton");
					}
				}
			}
		}

		// Explicitly start dynamically attached components regardless of ActorManager::Start map order.
		for (IComponent* comp : newlyAddedComponents)
		{
			if (comp) comp->Start();
		}
		actorManager.InvalidateComponentCache();

		if (player != nullptr && camera != nullptr)
		{
			SetupCameraModes(gameContext, camera, player->GetComponent<SkinnedModelComponent>());
		}
		m_needsPostStartFinalize = true;
	}

	void CombatModeComponent::FinalizePostStart(ActorManager& actorManager)
	{
		m_needsPostStartFinalize = false;
		Actor* player = GetPlayerActor(actorManager);
		// Re-apply dormant vessel poses once after all actors have run Start() so CombatStateMachineComponent::Start never overwrites them.
		for (const auto& pair : actorManager.GetAllActors())
		{
			Actor* actor = pair.second.get();
			if (!actor || actor == player) continue;
			if (auto* possessable = actor->GetComponent<PossessableComponent>())
			{
				if (!possessable->IsOccupied())
				{
					if (auto* sm = actor->GetComponent<CombatStateMachineComponent>())
					{
						sm->SetSimulationEnabled(false);
					}
					if (auto* cm = actor->GetComponent<CharacterMovementComponent>())
					{
						cm->SetMovementEnabled(false);
					}
					possessable->ApplyDormantAnimation(0.0f);
				}
			}
		}
	}

	void CombatModeComponent::UpdateViewportCursorAndFocus(GameContext& gameContext)
	{
		MatchFlowControllerComponent* matchFlow = m_owner ? m_owner->GetComponent<MatchFlowControllerComponent>() : nullptr;
		const GameFlowState flowState = matchFlow ? matchFlow->GetFlowState() : GameFlowState::Gameplay;
		const bool isMatchEnded = matchFlow ? matchFlow->IsMatchEnded() : false;
		const bool isPaused = gameContext.isSimulationPaused || (matchFlow && matchFlow->IsPauseMenuOpen());

		if (gameContext.isEditorApplication)
		{
			if (gameContext.isEditorOverlayVisible)
			{
				m_isGameViewFocused = false;
			}
			else
			{
				m_isGameViewFocused = ((flowState == GameFlowState::Gameplay || flowState == GameFlowState::Intro) && !isMatchEnded && !isPaused);
			}
		}
		else
		{
			m_isGameViewFocused = ((flowState == GameFlowState::Gameplay || flowState == GameFlowState::Intro) && !isMatchEnded && !isPaused);
		}

		gameContext.isGameViewFocused = m_isGameViewFocused;

		m_focusJustAcquired = (m_isGameViewFocused && !m_wasGameViewFocused);
		m_wasGameViewFocused = m_isGameViewFocused;

		if (m_focusJustAcquired && gameContext.inputManager != nullptr)
		{
			gameContext.inputManager->ResetMouseDelta();
		}

		if (!m_isGameViewFocused)
		{
			::ClipCursor(nullptr);
#if HEIN_WITH_EDITOR
			if (ImGui::GetCurrentContext())
			{
				ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
				ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
			}
			const bool skipRedundantEditorSetMode = gameContext.isEditorApplication &&
				(DirectX::Mouse::Get().GetState().positionMode == DirectX::Mouse::MODE_ABSOLUTE);
#else
			constexpr bool skipRedundantEditorSetMode = false;
#endif
			::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
			if (!skipRedundantEditorSetMode)
			{
				try
				{
					DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
				}
				catch (...)
				{
				}
			}
			int safety = 0;
			while (::ShowCursor(TRUE) < 0 && safety++ < 16)
			{
			}
		}
		else
		{
#if HEIN_WITH_EDITOR
			if (ImGui::GetCurrentContext())
			{
				ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
				ImGui::SetMouseCursor(ImGuiMouseCursor_None);
			}
#endif
			::SetCursor(nullptr);
			DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_RELATIVE);
			int safety = 0;
			while (::ShowCursor(FALSE) >= 0 && safety++ < 16)
			{
			}

			HWND hWnd = gameContext.deviceResources.GetWindow();
			if (hWnd != nullptr && ::GetForegroundWindow() == hWnd)
			{
				const D3D11_VIEWPORT& gameVp = gameContext.gameViewport;
				if (gameVp.Width > 10.0f && gameVp.Height > 10.0f)
				{
					POINT ptTopLeft = { static_cast<LONG>(gameVp.TopLeftX), static_cast<LONG>(gameVp.TopLeftY) };
					POINT ptBottomRight = { static_cast<LONG>(gameVp.TopLeftX + gameVp.Width), static_cast<LONG>(gameVp.TopLeftY + gameVp.Height) };
					::ClientToScreen(hWnd, &ptTopLeft);
					::ClientToScreen(hWnd, &ptBottomRight);
					RECT clipRect = { ptTopLeft.x, ptTopLeft.y, ptBottomRight.x, ptBottomRight.y };
					::ClipCursor(&clipRect);
				}
				else
				{
					::ClipCursor(nullptr);
				}
			}
		}
	}

	void CombatModeComponent::UpdateTargetPosition(ActorManager& actorManager)
	{
		Actor* player = GetPlayerActor(actorManager);
		if (!player) return;
		auto* pTransform = player->GetComponent<TransformComponent>();
		if (!pTransform) return;

		const DirectX::SimpleMath::Vector3 playerPos = pTransform->GetPosition();
		DirectX::SimpleMath::Vector3 targetPos = playerPos + DirectX::SimpleMath::Vector3(0.0f, GameConstants::Camera::TargetHeadVerticalOffset, 0.0f);
		if (auto* pModel = player->GetComponent<SkinnedModelComponent>())
		{
			const DirectX::SimpleMath::Vector3 headPos = pModel->GetBoneWorldPosition(
				HumanoidBone::HeadTop,
				pTransform->GetWorldMatrix()
			);
			if (headPos != DirectX::SimpleMath::Vector3::Zero &&
				(headPos - playerPos).LengthSquared() <= GameConstants::Camera::MaxValidHeadDistanceSq)
			{
				targetPos = headPos;
			}
		}

		auto* pSM = player->GetComponent<CombatStateMachineComponent>();
		const float heightAboveRoot = targetPos.y - playerPos.y;
		const auto* curConfig = pSM ? pSM->GetCurrentStateConfig() : nullptr;
		const bool isDodging = (curConfig && curConfig->IsDodgeState()) || (heightAboveRoot < 6.0f);
		if (!isDodging && heightAboveRoot > 8.0f)
		{
			m_standingCameraHeight = heightAboveRoot;
		}
		if (isDodging)
		{
			// Maintain stable standing camera height above root during low dodge/roll animations.
			targetPos.y = playerPos.y + m_standingCameraHeight;
		}
		m_targetPos = targetPos;
	}

	void CombatModeComponent::RouteCameraAndPlayerInput(GameContext& gameContext, float /*rawDt*/)
	{
		if (!gameContext.actorManager) return;
		ActorManager& actorManager = *gameContext.actorManager;
		MatchFlowControllerComponent* matchFlow = m_owner ? m_owner->GetComponent<MatchFlowControllerComponent>() : nullptr;
		PossessionControllerComponent* possession = m_owner ? m_owner->GetComponent<PossessionControllerComponent>() : nullptr;

		const GameFlowState flowState = matchFlow ? matchFlow->GetFlowState() : GameFlowState::Gameplay;
		const bool isMatchEnded = matchFlow ? matchFlow->IsMatchEnded() : false;
		const bool isPaused = gameContext.isSimulationPaused || (matchFlow && matchFlow->IsPauseMenuOpen());
		const bool isGhost = possession ? possession->IsGhost() : false;
		const bool isDying = possession ? possession->IsDying() : false;
		const bool isSlingshotActive = possession ? possession->IsSlingshotActive() : false;
		const bool isSceneViewOnly = gameContext.isEditorOverlayVisible &&
			(gameContext.viewportLayout == EditorViewportLayout::SceneViewOnly);

		CameraController* camera = GetActiveCameraController(gameContext);
		Actor* player = GetPlayerActor(actorManager);

		// Camera Input Routing
		if (!isSceneViewOnly && camera != nullptr)
		{
#if HEIN_WITH_EDITOR
			if (gameContext.isEditorApplication && gameContext.isEditorOverlayVisible)
			{
				// Windowed Editor Mode: orbit/zoom Game View using ImGui mouse deltas without locking cursor.
				if (ImGui::GetCurrentContext())
				{
					CameraInputState cameraInput;
					ImGuiIO& io = ImGui::GetIO();
					const D3D11_VIEWPORT& vp = gameContext.gameViewport;
					const bool isMouseInGame =
						(vp.Width > 10.0f && vp.Height > 10.0f &&
						io.MousePos.x >= vp.TopLeftX && io.MousePos.x <= vp.TopLeftX + vp.Width &&
						io.MousePos.y >= vp.TopLeftY && io.MousePos.y <= vp.TopLeftY + vp.Height);
					const bool isGameHovered = isMouseInGame || gameContext.isGameViewHovered;
					const bool isRightDown = gameContext.mouseState.rightButton || io.MouseDown[ImGuiMouseButton_Right];
					const bool isMiddleDown = gameContext.mouseState.middleButton || io.MouseDown[ImGuiMouseButton_Middle];
					const bool isGizmoActive = ImGuizmo::IsOver() || ImGuizmo::IsUsing();

					if ((isGameHovered || isRightDown || isMiddleDown) && !isGizmoActive)
					{
						cameraInput.mouseX = io.MouseDelta.x;
						cameraInput.mouseY = io.MouseDelta.y;
						cameraInput.isRightMouseDown = isRightDown;
						cameraInput.isMiddleMouseDown = isMiddleDown;
						cameraInput.scrollWheelDelta = io.MouseWheel * 120.0f;
						cameraInput.ignoreScroll = (io.MouseWheel == 0.0f);
						cameraInput.ignoreMovement = false;
						camera->ProcessInput(cameraInput);
					}
				}
			}
			else
#endif
			if (flowState == GameFlowState::Intro || isMatchEnded || !m_isGameViewFocused || m_focusJustAcquired)
			{
				CameraInputState cameraInput;
				cameraInput.mouseX = 0.0f;
				cameraInput.mouseY = 0.0f;
				cameraInput.isLeftMouseDown = false;
				cameraInput.scrollWheelDelta = 0.0f;
				cameraInput.ignoreScroll = true;
				cameraInput.ignoreMovement = true;
				camera->ProcessInput(cameraInput);
			}
			else
			{
				CameraInputState cameraInput;
				const DirectX::Mouse::State& mouseState = gameContext.mouseState;
				if (mouseState.positionMode == DirectX::Mouse::MODE_RELATIVE)
				{
					cameraInput.mouseX = static_cast<float>(mouseState.x);
					cameraInput.mouseY = static_cast<float>(mouseState.y);
				}
				else if (gameContext.inputManager)
				{
					const auto mouseDelta = gameContext.inputManager->GetMouseDelta();
					cameraInput.mouseX = static_cast<float>(mouseDelta.first);
					cameraInput.mouseY = static_cast<float>(mouseDelta.second);
				}
				cameraInput.isLeftMouseDown = mouseState.leftButton;
				cameraInput.scrollWheelDelta = 0.0f;
				cameraInput.ignoreScroll = true;
				cameraInput.ignoreMovement = false;
				camera->ProcessInput(cameraInput);

				CameraType targetCameraType = CameraType::Spring;
				bool cameraSwitchRequested = gameContext.inputManager &&
					gameContext.inputManager->WasCameraSwitchPressed(gameContext, targetCameraType);

				if (!cameraSwitchRequested &&
					(gameContext.keyboardTracker.pressed.Tab ||
					gameContext.mouseButtonTracker.middleButton == DirectX::Mouse::ButtonStateTracker::PRESSED))
				{
					if (!isGhost && (!player || !IsActorGhostMode(player)))
					{
						targetCameraType = CameraType::LockOn;
						cameraSwitchRequested = true;
					}
				}

				if (cameraSwitchRequested && !isSlingshotActive)
				{
					if (targetCameraType == CameraType::Spring)
					{
						camera->RequestSwitch(targetCameraType);
					}
					else if (targetCameraType == CameraType::LockOn)
					{
						if (camera->GetCurrentCameraType() == CameraType::LockOn)
						{
							camera->RequestSwitch(CameraType::Spring);
							camera->ApplyRequest();
						}
						else if (!isGhost && (!player || !IsActorGhostMode(player)))
						{
							const DirectX::SimpleMath::Vector3 camPos = camera->GetPosition();
							const DirectX::SimpleMath::Vector3 camForward = DirectX::SimpleMath::Vector3::Transform(
								DirectX::SimpleMath::Vector3::Forward,
								camera->GetRotation()
							);
							const float lockRange = std::max(260.0f, camera->GetLockOnCameraConfig().maxLockRange);
							ActorID bestTarget = LockOnCameraMode::FindBestLockOnTarget(
								&actorManager,
								player ? player->GetID() : INVALID_ACTOR_ID,
								camPos,
								camForward,
								lockRange
							);
							if (bestTarget == INVALID_ACTOR_ID && player != nullptr)
							{
								const auto* playerTrans = player->GetComponent<TransformComponent>();
								const auto* playerFaction = player->GetComponent<FactionComponent>();
								if (playerTrans != nullptr)
								{
									float nearestDistSq = lockRange * lockRange;
									for (FactionComponent* candFaction : actorManager.GetActiveComponents<FactionComponent>())
									{
										if (!candFaction || !candFaction->IsTargetable()) continue;
										Actor* cand = candFaction->GetOwner();
										if (!cand || cand == player || !cand->IsActive()) continue;
										if (playerFaction != nullptr && !playerFaction->IsHostileTo(candFaction)) continue;
										if (const auto* health = cand->GetComponent<HealthComponent>())
										{
											if (health->isDead()) continue;
										}
										if (const auto* candTrans = cand->GetComponent<TransformComponent>())
										{
											const float dSq = DirectX::SimpleMath::Vector3::DistanceSquared(
												playerTrans->GetPosition(),
												candTrans->GetPosition()
											);
											if (dSq < nearestDistSq)
											{
												nearestDistSq = dSq;
												bestTarget = cand->GetID();
											}
										}
									}
								}
							}
							if (bestTarget != INVALID_ACTOR_ID)
							{
								camera->RequestSwitch(CameraType::LockOn);
								camera->ApplyRequest();
								if (auto* lockOn = dynamic_cast<LockOnCameraMode*>(camera->GetCurrentCameraMode()))
								{
									lockOn->SetTargetID(bestTarget);
								}
							}
							else
							{
								if (camera->GetCurrentCameraType() != CameraType::Spring)
								{
									camera->RequestSwitch(CameraType::Spring);
									camera->ApplyRequest();
								}
								if (auto* springCam = dynamic_cast<SpringCameraMode*>(camera->GetCurrentCameraMode()))
								{
									springCam->RecenterBehindActor();
								}
							}
						}
					}
					else
					{
						camera->RequestSwitch(targetCameraType);
					}
				}
			}
		}

		// Player Input Routing
		const bool canControlPlayer =
			gameContext.isPlaying &&
			player != nullptr &&
			!isDying &&
			!isSlingshotActive &&
			flowState == GameFlowState::Gameplay &&
			!isMatchEnded &&
			!isSceneViewOnly &&
			m_isGameViewFocused &&
			!isPaused;

		if (canControlPlayer)
		{
			if (auto* inputComp = player->GetComponent<PlayerInputComponent>())
			{
				inputComp->BroadcastInputActions(gameContext);
				inputComp->ProcessInput(gameContext);
			}
		}
		else if (gameContext.isPlaying && player != nullptr && gameContext.isEditorApplication && !m_isGameViewFocused)
		{
			if (auto* messenger = Messenger::GetInstance())
			{
				messenger->Notify(player->GetID(), GameplayMessage::COMBAT_STOP_MOVEMENT);
				messenger->Notify(player->GetID(), GameplayMessage::COMBAT_STOP_BLOCK);
			}
			if (auto* inputComp = player->GetComponent<PlayerInputComponent>())
			{
				inputComp->ProcessInput(gameContext);
			}
		}
		else if (gameContext.isPlaying && player != nullptr && flowState == GameFlowState::Intro)
		{
			if (auto* bb = player->GetComponent<CombatBlackBoard>())
			{
				bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
				bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
				bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
			}
			if (auto* rb = player->GetComponent<RigidBodyComponent>())
			{
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
			}
			if (auto* cm = player->GetComponent<CharacterMovementComponent>())
			{
				cm->ClearImpulse();
			}
			if (auto* animator = player->GetComponent<AnimatorComponent>())
			{
				if (animator->HasAnimation("Idle"))
				{
					animator->CrossfadeAnimation("Idle", 0.12f, false);
				}
			}
		}
	}

	void CombatModeComponent::UpdateWorldGameplayDirectors(GameContext& gameContext, float worldDt)
	{
		if (!gameContext.actorManager || !gameContext.isPlaying || gameContext.isSimulationPaused) return;
		ActorManager& actorManager = *gameContext.actorManager;
		MatchFlowControllerComponent* matchFlow = m_owner ? m_owner->GetComponent<MatchFlowControllerComponent>() : nullptr;
		PossessionControllerComponent* possession = m_owner ? m_owner->GetComponent<PossessionControllerComponent>() : nullptr;

		const GameFlowState flowState = matchFlow ? matchFlow->GetFlowState() : GameFlowState::Gameplay;
		const bool isMatchEnded = matchFlow ? matchFlow->IsMatchEnded() : false;
		if (flowState != GameFlowState::Gameplay) return;

		for (EncounterTriggerComponent* enc : actorManager.GetActiveComponents<EncounterTriggerComponent>())
		{
			if (enc != nullptr)
			{
				enc->UpdateEncounter(worldDt, gameContext);
			}
		}

		Actor* player = GetPlayerActor(actorManager);
		const bool isPlayerGhost = (possession && possession->IsGhost()) || IsActorGhostMode(player);
		TransformComponent* pTrans = (player && !isPlayerGhost) ? player->GetComponent<TransformComponent>() : nullptr;

		if (pTrans != nullptr)
		{
			for (EncounterTriggerComponent* enc : actorManager.GetActiveComponents<EncounterTriggerComponent>())
			{
				if (enc != nullptr && enc->IsEnabled() && !enc->HasTriggered())
				{
					if (enc->CheckAndTrigger(gameContext, pTrans->GetPosition()))
					{
						if (matchFlow)
						{
							const ActorID ownerID = enc->GetOwner() ? enc->GetOwner()->GetID() : INVALID_ACTOR_ID;
							matchFlow->NotifyEncounterTriggered(ownerID);
						}
						break;
					}
				}
			}
		}

		const bool allowWorldInteract = gameContext.isPlaying && !isMatchEnded;
		for (ScenePortalComponent* portal : actorManager.GetActiveComponents<ScenePortalComponent>())
		{
			if (portal != nullptr)
			{
				portal->UpdatePortalProximity(gameContext, player, allowWorldInteract);
			}
		}

		for (InteractableSpawnerComponent* spawner : actorManager.GetActiveComponents<InteractableSpawnerComponent>())
		{
			if (spawner != nullptr)
			{
				spawner->UpdateInteractable(gameContext, actorManager, player, allowWorldInteract);
			}
		}

		for (PhasedEncounterComponent* director : actorManager.GetActiveComponents<PhasedEncounterComponent>())
		{
			if (director != nullptr)
			{
				director->UpdateDirector(gameContext, actorManager, player, isPlayerGhost, allowWorldInteract, worldDt);
			}
		}
	}
}
