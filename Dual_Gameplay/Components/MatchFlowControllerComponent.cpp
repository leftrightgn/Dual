#include "pch.h"
#include "MatchFlowControllerComponent.h"
#include "CombatModeComponent.h"
#include "PossessionControllerComponent.h"
#include "EncounterTriggerComponent.h"
#include "BehaviourTreeComponent.h"
#include "CombatStateMachineComponent.h"
#include "CharacterMovementComponent.h"
#include "FactionComponent.h"
#include "HealthComponent.h"
#include "PlayerInputComponent.h"
#include "PossessableComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Factory/ActorFactory.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/CinematicMode.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Camera/SpringCameraMode.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/FrameWork/GameContext.h"
#include "../../External/Engine/Scene/SceneManager.h"
#include "../../External/Engine/System/AudioSystem.h"
#include "../../External/Engine/System/PostProcessSystem.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <vector>

namespace HEIN
{
static CombatModeComponent* FindCombatMode(Actor* owner, ActorManager* actorManager)
{
	if (owner)
	{
		if (auto* combat = owner->GetComponent<CombatModeComponent>()) return combat;
	}
	if (!actorManager) return nullptr;
	for (const auto& pair : actorManager->GetAllActors())
	{
		if (!pair.second) continue;
		if (auto* combat = pair.second->GetComponent<CombatModeComponent>()) return combat;
	}
	return nullptr;
}

static PossessionControllerComponent* FindPossessionController(Actor* owner, ActorManager* actorManager)
{
	if (owner)
	{
		if (auto* possession = owner->GetComponent<PossessionControllerComponent>()) return possession;
	}
	if (!actorManager) return nullptr;
	for (const auto& pair : actorManager->GetAllActors())
	{
		if (!pair.second) continue;
		if (auto* possession = pair.second->GetComponent<PossessionControllerComponent>()) return possession;
	}
	return nullptr;
}

static GameFlowStateMachineComponent* FindGameFlowComponent(Actor* owner, ActorManager* actorManager)
{
	if (owner)
	{
		if (auto* flow = owner->GetComponent<GameFlowStateMachineComponent>()) return flow;
	}
	if (!actorManager) return nullptr;
	for (const auto& pair : actorManager->GetAllActors())
	{
		if (!pair.second) continue;
		if (auto* flow = pair.second->GetComponent<GameFlowStateMachineComponent>()) return flow;
	}
	return nullptr;
}

static EncounterTriggerComponent* FindActiveEncounter(ActorManager& actorManager, ActorID& activeEncounterActorID)
{
	if (activeEncounterActorID != INVALID_ACTOR_ID)
	{
		if (Actor* actor = actorManager.GetActor(activeEncounterActorID))
		{
			if (auto* enc = actor->GetComponent<EncounterTriggerComponent>()) return enc;
		}
	}
	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* actor = pair.second.get();
		if (!actor || !actor->IsActive()) continue;
		if (auto* enc = actor->GetComponent<EncounterTriggerComponent>())
		{
			if (enc->IsPlayingCutscene())
			{
				activeEncounterActorID = pair.first;
				return enc;
			}
		}
	}
	return nullptr;
}

static std::wstring ResolveEndScreenFontPath()
{
	std::wstring defaultFontPath;
	const auto discoveredFonts = UIComponent::GetDiscoveredFontPaths();
	for (const auto& fontPath : discoveredFonts)
	{
		if (fontPath.find(L"Cinzel-Bold") != std::wstring::npos || fontPath.find(L"ITZorak") != std::wstring::npos)
		{
			defaultFontPath = fontPath;
			break;
		}
	}
	if (defaultFontPath.empty() && !discoveredFonts.empty())
	{
		defaultFontPath = discoveredFonts.front();
	}
	return defaultFontPath;
}

static void HideAndCacheUIActor(
	ActorManager& actorManager,
	ActorID& cachedID,
	const std::string& actionId,
	const std::wstring& fallbackName
)
{
	Actor* uiActor = (cachedID != INVALID_ACTOR_ID) ? actorManager.GetActor(cachedID) : nullptr;
	if (!uiActor)
	{
		uiActor = UIComponent::FindActorByActionId(actorManager, actionId, fallbackName);
	}
	if (uiActor)
	{
		uiActor->SetVisible(false);
		uiActor->SetActive(false);
		cachedID = uiActor->GetID();
	}
	else
	{
		cachedID = INVALID_ACTOR_ID;
	}
}

MatchFlowControllerComponent::MatchFlowControllerComponent(Actor* owner)
	: IComponent(owner)
{
}

void MatchFlowControllerComponent::Start()
{
	// Always boot into clean Gameplay state so stale serialized Victory/GameOver states never leak into a fresh run.
	m_flowState = GameFlowState::Gameplay;
	m_flowTimer = 0.0f;
	m_victoryTimer = 0.0f;
	m_gameOverTimer = 0.0f;
	m_hasPlayedIntro = false;
	m_isVictory = false;
	m_isGameOver = false;
	m_isPauseMenuOpen = false;
	m_activeEncounterActorID = INVALID_ACTOR_ID;

	GameContext* ctx = GetGameContext();
	if (!ctx || !ctx->actorManager) return;

	ctx->isSimulationPaused = false;
	if (auto* flowComp = FindGameFlowComponent(m_owner, ctx->actorManager))
	{
		flowComp->SetHasPlayedIntro(false);
	}
	InitializeSceneUIAndSpawns(*ctx);
}

void MatchFlowControllerComponent::Update(float deltaTime)
{
	GameContext* ctx = GetGameContext();
	if (!ctx || !ctx->actorManager || !ctx->isPlaying) return;

	const bool wasPausedAtEntry = m_isPauseMenuOpen;
	CombatModeComponent* combat = FindCombatMode(m_owner, ctx->actorManager);
	bool escapeConsumed = false;

	// In Editor overlay mode with focused Game View, Escape releases viewport focus back to the editor instead of pausing.
	if (ctx->isEditorApplication && ctx->isEditorOverlayVisible && combat && combat->IsGameViewFocused())
	{
#if HEIN_WITH_EDITOR
		const bool isEscape = InputManager::WasActionPressed(*ctx, InputAction::Escape) || ImGui::IsKeyPressed(ImGuiKey_Escape);
#else
		const bool isEscape = InputManager::WasActionPressed(*ctx, InputAction::Escape);
#endif
		if (isEscape)
		{
			combat->SetGameViewFocused(false);
			combat->UpdateViewportCursorAndFocus(*ctx);
			escapeConsumed = true;
		}
	}
	else if (m_flowState == GameFlowState::Gameplay && !IsMatchEnded())
	{
		if (InputManager::WasActionPressed(*ctx, InputAction::Escape))
		{
			SetPauseMenuOpen(!m_isPauseMenuOpen, *ctx);
			escapeConsumed = true;
		}
	}

	if (m_isPauseMenuOpen)
	{
		UpdatePauseMenu(*ctx);
		return;
	}

	// If Escape just closed the pause menu during UpdatePausedAll, defer gameplay flow checks to the next unpaused tick.
	if (wasPausedAtEntry) return;

	if (m_flowState == GameFlowState::Intro)
	{
		if (!escapeConsumed)
		{
			// Allow skipping the intro cutscene with Space, Enter, Escape, or Jump while keeping Q free for Soul Sling.
#if HEIN_WITH_EDITOR
			const bool skipIntro = ImGui::IsKeyPressed(ImGuiKey_Space) ||
				ImGui::IsKeyPressed(ImGuiKey_Enter) ||
				ImGui::IsKeyPressed(ImGuiKey_Escape) ||
				InputManager::WasActionPressed(*ctx, InputAction::Jump);
#else
			const bool skipIntro = InputManager::WasActionPressed(*ctx, InputAction::Jump) ||
				InputManager::WasActionPressed(*ctx, InputAction::Escape);
#endif
			if (skipIntro)
			{
				if (auto* enc = FindActiveEncounter(*ctx->actorManager, m_activeEncounterActorID))
				{
					enc->SkipCutscene(*ctx);
				}
				ChangeFlowState(GameFlowState::Gameplay, *ctx);
				return;
			}
		}
		UpdateIntroState(*ctx, deltaTime);
	}
	else if (m_flowState == GameFlowState::Gameplay)
	{
		UpdateGameplayFlowChecks(*ctx, deltaTime);
	}
}

void MatchFlowControllerComponent::LateUpdate(float deltaTime)
{
	GameContext* ctx = GetGameContext();
	if (!ctx || !ctx->actorManager || !ctx->isPlaying || ctx->isSimulationPaused) return;

	if (m_flowState == GameFlowState::Gameplay && !IsMatchEnded())
	{
		EvaluateDeathsAndWinCondition(*ctx, deltaTime);
	}

	if (m_flowState == GameFlowState::Victory || m_isVictory)
	{
		UpdateEndScreenFlow(*ctx, ctx->rawDeltaTime, m_victoryTimer, false);
	}
	else if (m_flowState == GameFlowState::GameOver || m_isGameOver)
	{
		UpdateEndScreenFlow(*ctx, ctx->rawDeltaTime, m_gameOverTimer, true);
	}
}

void MatchFlowControllerComponent::OnInspectorGUI(GameContext& gameContext)
{
#if HEIN_WITH_EDITOR
	const char* stateLabel = "Gameplay";
	switch (m_flowState)
	{
	case GameFlowState::Intro:
		stateLabel = "Intro";
		break;
	case GameFlowState::Gameplay:
		stateLabel = "Gameplay";
		break;
	case GameFlowState::Victory:
		stateLabel = "Victory";
		break;
	case GameFlowState::GameOver:
		stateLabel = "GameOver";
		break;
	}

	ImGui::Text("Flow State: %s", stateLabel);
	ImGui::Text("Pause Menu Open: %s", m_isPauseMenuOpen ? "Yes" : "No");
	ImGui::Text("Has Played Intro: %s", m_hasPlayedIntro ? "Yes" : "No");
	ImGui::Text("Active Encounter ActorID: %u", static_cast<unsigned int>(m_activeEncounterActorID));

	if (gameContext.isPlaying)
	{
		ImGui::Separator();
		if (ImGui::Button("Trigger Victory"))
		{
			ChangeFlowState(GameFlowState::Victory, gameContext);
		}
		ImGui::SameLine();
		if (ImGui::Button("Trigger Game Over"))
		{
			ChangeFlowState(GameFlowState::GameOver, gameContext);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset Match"))
		{
			ResetMatch(gameContext);
		}
	}
#else
	(void)gameContext;
#endif
}

nlohmann::json MatchFlowControllerComponent::Serialize()
{
	// Match flow state is strictly runtime-only so saved scenes never persist stale end-screen states.
	return nlohmann::json::object();
}

void MatchFlowControllerComponent::Deserialize(const nlohmann::json& /*data*/)
{
}

void MatchFlowControllerComponent::NotifyEncounterTriggered(ActorID encounterOwnerID)
{
	m_activeEncounterActorID = encounterOwnerID;
	m_flowState = GameFlowState::Intro;
	m_flowTimer = 0.0f;
	m_hasPlayedIntro = true;
}

void MatchFlowControllerComponent::ChangeFlowState(GameFlowState newState, GameContext& gameContext)
{
	if (m_flowState == newState) return;
	m_flowState = newState;
	m_flowTimer = 0.0f;

	ActorManager* actorManager = gameContext.actorManager;
	GameFlowStateMachineComponent* flowComp = FindGameFlowComponent(m_owner, actorManager);
	if (flowComp)
	{
		flowComp->ChangeState(newState, gameContext);
	}

	CombatModeComponent* combat = FindCombatMode(m_owner, actorManager);
	PossessionControllerComponent* possession = FindPossessionController(m_owner, actorManager);
	CameraController* camera = combat ? combat->GetActiveCameraController(gameContext) : gameContext.mainCamera;

	switch (m_flowState)
	{
	case GameFlowState::Intro:
		m_hasPlayedIntro = true;
		if (flowComp)
		{
			flowComp->SetHasPlayedIntro(true);
			flowComp->FreezeBossAndPlayer(gameContext);
		}
		else if (actorManager && combat)
		{
			if (Actor* enemy = combat->GetEnemyActor(*actorManager))
			{
				if (auto* bt = enemy->GetComponent<BehaviourTreeComponent>())
				{
					bt->SetPaused(true);
				}
				if (auto* bb = enemy->GetComponent<CombatBlackBoard>())
				{
					bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
					bb->isAttacking = false;
					bb->activeNodeName = "Cinematic (Paused)";
				}
				if (auto* faction = enemy->GetComponent<FactionComponent>())
				{
					faction->SetLockedOn(false);
				}
				if (auto* rb = enemy->GetComponent<RigidBodyComponent>())
				{
					rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
				}
				if (auto* cm = enemy->GetComponent<CharacterMovementComponent>())
				{
					cm->ClearImpulse();
				}
				if (auto* enemySm = enemy->GetComponent<CombatStateMachineComponent>())
				{
					if (enemySm->GetCurrentStateName() != "Idle")
					{
						enemySm->ChangeState("Idle", 0.1f);
					}
				}
				if (auto* animator = enemy->GetComponent<AnimatorComponent>())
				{
					if (animator->HasAnimation("Idle"))
					{
						animator->ChangeAnimation("Idle");
					}
				}
			}
		}
		if (camera)
		{
			camera->RequestSwitch(CameraType::Cinematic);
			camera->ApplyRequest();
			if (auto* cinematic = dynamic_cast<CinematicMode*>(camera->GetCurrentCameraMode()))
			{
				cinematic->Play();
			}
		}
		break;

	case GameFlowState::Gameplay:
		{
			EncounterTriggerComponent* activeEnc = actorManager
				? FindActiveEncounter(*actorManager, m_activeEncounterActorID)
				: nullptr;
			if (activeEnc != nullptr)
			{
				// The encounter component manages delayed AI wake-up and unfreezing once camera blend completes.
			}
			else if (flowComp)
			{
				flowComp->UnfreezeBossAndPlayer(gameContext);
			}
			else if (actorManager && combat)
			{
				if (Actor* enemy = combat->GetEnemyActor(*actorManager))
				{
					if (auto* bt = enemy->GetComponent<BehaviourTreeComponent>())
					{
						bt->SetPaused(false);
					}
					if (auto* animator = enemy->GetComponent<AnimatorComponent>())
					{
						if (animator->HasAnimation("Idle"))
						{
							animator->ChangeAnimation("Idle");
						}
					}
				}
			}

			if (camera && actorManager)
			{
				Actor* player = combat ? combat->GetPlayerActor(*actorManager) : nullptr;
				const bool isGhostPlayer = (possession && possession->IsGhost()) || CombatModeComponent::IsActorGhostMode(player);
				const bool lockOnEnd = (activeEnc != nullptr && activeEnc->IsLockOnOnEndEnabled());
				if (lockOnEnd && !isGhostPlayer && m_activeEncounterActorID != INVALID_ACTOR_ID &&
					actorManager->GetActor(m_activeEncounterActorID) != nullptr)
				{
					if (camera->GetCurrentCameraType() != CameraType::LockOn)
					{
						camera->RequestSwitch(CameraType::LockOn);
						camera->ApplyRequest();
					}
					if (auto* lockOn = dynamic_cast<LockOnCameraMode*>(camera->GetCurrentCameraMode()))
					{
						lockOn->SetTargetID(m_activeEncounterActorID);
					}
				}
				else if (camera->GetCurrentCameraType() != CameraType::LockOn || isGhostPlayer)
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
				camera->UpdateMouseMode();
			}
		}
		break;

	case GameFlowState::Victory:
		TriggerVictory(gameContext);
		break;

	case GameFlowState::GameOver:
		TriggerGameOver(gameContext);
		break;
	}
}

void MatchFlowControllerComponent::SetPauseMenuOpen(bool open, GameContext& gameContext)
{
	m_isPauseMenuOpen = open;
	gameContext.isSimulationPaused = open;

	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	if (open)
	{
		ActivateEndScreenBanner(
			actorManager,
			m_pauseBannerID,
			"PauseBanner",
			L"PauseBanner",
			"P A U S E D",
			DirectX::SimpleMath::Vector4(0.95f, 0.88f, 0.65f, 1.0f)
		);
		ActivateEndScreenButton(
			actorManager,
			m_resumeButtonID,
			"ResumeButton",
			L"ResumeButton",
			"RESUME",
			DirectX::SimpleMath::Vector2(514.2f, 324.0f),
			DirectX::SimpleMath::Vector2(280.0f, 50.0f),
			true
		);
		ActivateEndScreenButton(
			actorManager,
			m_backToTitleButtonID,
			"BackToTitleButton",
			L"BackToTitleButton",
			"BACK TO TITLE",
			DirectX::SimpleMath::Vector2(514.2f, 396.0f),
			DirectX::SimpleMath::Vector2(280.0f, 50.0f),
			true
		);
		actorManager.InvalidateComponentCache();
	}
	else
	{
		HideAndCacheUIActor(actorManager, m_pauseBannerID, "PauseBanner", L"PauseBanner");
		HideAndCacheUIActor(actorManager, m_resumeButtonID, "ResumeButton", L"ResumeButton");
		if (!IsMatchEnded())
		{
			HideAndCacheUIActor(actorManager, m_backToTitleButtonID, "BackToTitleButton", L"BackToTitleButton");
		}
		actorManager.InvalidateComponentCache();
	}

	// Immediately sync viewport cursor/focus so the mouse unlocks or re-captures on the exact same frame.
	if (CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager))
	{
		combat->UpdateViewportCursorAndFocus(gameContext);
	}
}

void MatchFlowControllerComponent::TriggerVictory(GameContext& gameContext)
{
	if (m_isVictory) return;
	m_isVictory = true;
	m_victoryTimer = 0.0f;

	PrepareEndScreenActorAndCamera(gameContext);

	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	if (CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager))
	{
		if (Actor* enemy = combat->GetEnemyActor(actorManager))
		{
			actorManager.DestroyID(enemy->GetID());
		}
		if (combat->GetEnemyActorID() != INVALID_ACTOR_ID)
		{
			actorManager.DestroyID(combat->GetEnemyActorID());
		}
		combat->SetEnemyActorID(INVALID_ACTOR_ID);
	}

	ActivateEndScreenBanner(
		actorManager,
		m_victoryBannerID,
		"VictoryBanner",
		L"VictoryBanner",
		"Y O U   W I N",
		DirectX::SimpleMath::Vector4(0.98f, 0.86f, 0.38f, 1.0f)
	);
	ActivateEndScreenButton(
		actorManager,
		m_backToTitleButtonID,
		"BackToTitleButton",
		L"BackToTitleButton",
		"BACK TO TITLE",
		DirectX::SimpleMath::Vector2(514.2f, 336.186f),
		DirectX::SimpleMath::Vector2(280.0f, 50.0f),
		false
	);
	actorManager.InvalidateComponentCache();
}

void MatchFlowControllerComponent::TriggerGameOver(GameContext& gameContext)
{
	if (m_isGameOver) return;
	m_isGameOver = true;
	m_gameOverTimer = 0.0f;

	ActorManager* actorManager = gameContext.actorManager;
	// End any active intercept slow-motion or Soul Realm post-process override before showing GameOver UI.
	if (PossessionControllerComponent* possession = FindPossessionController(m_owner, actorManager))
	{
		possession->GetPossessionSystem().ClearTransitionState();
	}
	gameContext.worldTimeScale = 1.0f;
	if (gameContext.postProcessSystem)
	{
		gameContext.postProcessSystem->ClearRuntimeOverride();
	}

	PrepareEndScreenActorAndCamera(gameContext);
	if (!actorManager) return;

	ActivateEndScreenBanner(
		*actorManager,
		m_gameOverBannerID,
		"GameOverBanner",
		L"GameOverBanner",
		"Y O U   D I E D",
		DirectX::SimpleMath::Vector4(0.85f, 0.12f, 0.12f, 1.0f)
	);
	ActivateEndScreenButton(
		*actorManager,
		m_backToTitleButtonID,
		"BackToTitleButton",
		L"BackToTitleButton",
		"BACK TO TITLE",
		DirectX::SimpleMath::Vector2(514.2f, 336.186f),
		DirectX::SimpleMath::Vector2(280.0f, 50.0f),
		false
	);
	ActivateEndScreenButton(
		*actorManager,
		m_retryButtonID,
		"RetryButton",
		L"RetryButton",
		"RETRY",
		DirectX::SimpleMath::Vector2(514.2f, 406.0f),
		DirectX::SimpleMath::Vector2(280.0f, 50.0f),
		false
	);
	actorManager->InvalidateComponentCache();
}

void MatchFlowControllerComponent::HandleSoulGameOver(GameContext& gameContext)
{
	if (auto* flowComp = FindGameFlowComponent(m_owner, gameContext.actorManager))
	{
		if (flowComp->IsRespawnOnDeathEnabled())
		{
			RespawnPlayerInScene(gameContext);
			return;
		}
	}
	if (m_flowState != GameFlowState::GameOver)
	{
		ChangeFlowState(GameFlowState::GameOver, gameContext);
	}
}

void MatchFlowControllerComponent::RespawnPlayerInScene(GameContext& gameContext)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;
	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	PossessionControllerComponent* possession = FindPossessionController(m_owner, &actorManager);

	m_isGameOver = false;
	m_gameOverTimer = 0.0f;
	m_flowState = GameFlowState::Gameplay;

	// Capture in-flight Soul Sling actor IDs before clearing transition state so mid-air Souls are never stranded.
	ActorID flightSoulID = INVALID_ACTOR_ID;
	ActorID sourceVesselID = INVALID_ACTOR_ID;
	bool wasInGhostMode = false;
	if (possession)
	{
		const SlingshotVisualState prevSling = possession->GetPossessionSystem().GetVisualState();
		flightSoulID = prevSling.soulActorID;
		sourceVesselID = prevSling.sourceVesselID;
		wasInGhostMode = possession->IsGhost();
		possession->GetPossessionSystem().ClearTransitionState();
	}

	gameContext.worldTimeScale = 1.0f;
	if (gameContext.postProcessSystem)
	{
		gameContext.postProcessSystem->ClearRuntimeOverride();
	}

	Actor* activePlayer = combat ? combat->GetPlayerActor(actorManager) : nullptr;
	if (!activePlayer && sourceVesselID != INVALID_ACTOR_ID)
	{
		activePlayer = actorManager.GetActor(sourceVesselID);
	}
	const bool respawnAsGhost = (activePlayer != nullptr) && (wasInGhostMode || CombatModeComponent::IsActorGhostMode(activePlayer));
	if (possession)
	{
		possession->GetPossessionSystem().SetGhostState(respawnAsGhost);
	}

	// Clean up any separate flying Soul actor (such as one intercepted mid-air during a vessel swap).
	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* actor = pair.second.get();
		if (!actor || actor == activePlayer) continue;
		const bool isSeparateSoul = (actor->GetID() == flightSoulID) || (actor->GetActorType() == ActorType::Ghost);
		if (!isSeparateSoul) continue;

		actor->SetActive(false);
		actor->SetVisible(false);
		actor->TriggerHitstopFrames(0);
		if (auto* model = actor->GetComponent<SkinnedModelComponent>())
		{
			model->SetVisible(false);
		}
		if (auto* faction = actor->GetComponent<FactionComponent>())
		{
			faction->SetTargetable(false);
			faction->SetLockedOn(false);
			faction->SetTargetID(INVALID_ACTOR_ID);
		}
		if (auto* health = actor->GetComponent<HealthComponent>())
		{
			health->SetCurrentHealth((std::max)(1.0f, health->GetMaxHealth()));
			health->SetInvincible(false);
			health->SetGameplayInvincible(false);
		}
		if (auto* tr = actor->GetComponent<TransformComponent>())
		{
			const DirectX::SimpleMath::Vector3 euler = tr->GetRotationEuler();
			tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
		}
		if (auto* rb = actor->GetComponent<RigidBodyComponent>())
		{
			rb->SetKinematic(false);
			rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
		}
		if (auto* animator = actor->GetComponent<AnimatorComponent>())
		{
			if (animator->GetPoseSourceType() == PoseSourceType::MotionMatching)
			{
				animator->SetLocomotionDriven(true);
			}
		}
	}

	// Restore full health, stamina, mana, and combat state on all player-side vessels and the active player.
	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* actor = pair.second.get();
		if (!actor) continue;
		const bool isRespawnTarget = (actor == activePlayer) || (actor->GetComponent<PossessableComponent>() != nullptr);
		if (!isRespawnTarget) continue;

		if (auto* health = actor->GetComponent<HealthComponent>())
		{
			const float targetHp = CombatModeComponent::IsActorGhostMode(actor) ? 1.0f : (std::max)(1.0f, health->GetMaxHealth());
			health->SetCurrentHealth(targetHp);
			health->SetInvincible(false);
			health->SetGameplayInvincible(actor != activePlayer);
		}
		if (auto* bb = actor->GetComponent<CombatBlackBoard>())
		{
			bb->currentStamina = bb->maxStamina;
			bb->currentMana = bb->maxMana;
			bb->staminaRegenTimer = 0.0f;
			bb->manaRegenTimer = 0.0f;
			bb->dodgeCooldownTimer = 0.0f;
			bb->blockCooldownTimer = 0.0f;
			bb->consecutiveHitsTaken = 0;
			bb->isAttacking = false;
			bb->isJumping = false;
			bb->isSprinting = false;
			bb->isSprintExhausted = false;
			bb->isBlockBroken = false;
			bb->currentStance = CombatStance::Idle;
			bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		}
		if (auto* rb = actor->GetComponent<RigidBodyComponent>())
		{
			rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
		}
		if (auto* cm = actor->GetComponent<CharacterMovementComponent>())
		{
			cm->ClearImpulse();
		}
	}

	if (activePlayer != nullptr)
	{
		if (combat)
		{
			combat->SetPlayerActorID(activePlayer->GetID());
		}
		gameContext.activeViewerActorID = activePlayer->GetID();

		activePlayer->SetActive(true);
		activePlayer->SetVisible(true);
		activePlayer->TriggerHitstopFrames(0);

		// Respawn the active actor at its own authored floor spawn position to avoid overlapping other vessels.
		DirectX::SimpleMath::Vector3 respawnPos = m_initialPlayerSpawnPos;
		bool hasRespawnPos = m_hasInitialPlayerSpawnPos;
		if (auto it = m_initialActorSpawnPositions.find(activePlayer->GetID()); it != m_initialActorSpawnPositions.end())
		{
			respawnPos = it->second;
			hasRespawnPos = true;
		}
		if (auto* tr = activePlayer->GetComponent<TransformComponent>())
		{
			if (hasRespawnPos)
			{
				tr->SetPosition(respawnPos + DirectX::SimpleMath::Vector3(0.0f, 0.5f, 0.0f));
			}
			const DirectX::SimpleMath::Vector3 euler = tr->GetRotationEuler();
			tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
		}

		if (respawnAsGhost)
		{
			// Restore grounded playable Soul state so kinematic flight and locked air pose are completely cleared.
			if (auto* model = activePlayer->GetComponent<SkinnedModelComponent>())
			{
				model->SetVisible(true);
				model->SetGhostMode(true);
			}
			if (auto* faction = activePlayer->GetComponent<FactionComponent>())
			{
				faction->SetFactionMask(1u);
				faction->SetHostileMask(0u);
				faction->SetTargetable(true);
				faction->SetLockedOn(false);
				faction->SetTargetID(INVALID_ACTOR_ID);
			}
			if (auto* health = activePlayer->GetComponent<HealthComponent>())
			{
				health->SetMaxHealth(1.0f);
				health->SetCurrentHealth(1.0f);
				health->SetInvincible(false);
				health->SetGameplayInvincible(false);
			}
			if (auto* input = activePlayer->GetComponent<PlayerInputComponent>())
			{
				input->SetInputEnabled(true);
			}
			if (auto* move = activePlayer->GetComponent<CharacterMovementComponent>())
			{
				move->SetMovementEnabled(true);
				move->SetAutoCrossfadeLocomotion(true);
				move->SetAllowLockOnFacing(false);
				move->ClearImpulse();
			}
			if (auto* rb = activePlayer->GetComponent<RigidBodyComponent>())
			{
				rb->SetKinematic(false);
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
				rb->SetNeedsInitialSnap(true);
			}
			if (auto* col = activePlayer->GetComponent<CapsuleColliderComponent>())
			{
				col->SetEnabled(true);
				col->SetTrigger(false);
			}
			if (auto* animator = activePlayer->GetComponent<AnimatorComponent>())
			{
				if (animator->GetPoseSourceType() == PoseSourceType::MotionMatching)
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
			if (auto* sm = activePlayer->GetComponent<CombatStateMachineComponent>())
			{
				sm->SetSimulationEnabled(false);
			}
		}
		else
		{
			// Re-possess the active vessel so any mid-sling ReleaseVessel dormancy is fully reversed.
			ActorFactory::PossessVessel(activePlayer, actorManager, &gameContext);
			if (possession)
			{
				possession->RegisterVessel(activePlayer);
			}
			if (auto* rb = activePlayer->GetComponent<RigidBodyComponent>())
			{
				rb->SetKinematic(false);
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
				rb->SetNeedsInitialSnap(true);
			}
			if (auto* sm = activePlayer->GetComponent<CombatStateMachineComponent>())
			{
				sm->SetSimulationEnabled(true);
				if (sm->HasState("Idle"))
				{
					sm->ChangeState("Idle", 0.05f);
					sm->ApplyPendingState();
				}
			}
		}

		// Retarget all active hostile AI cleanly back to the respawned player actor.
		for (BehaviourTreeComponent* bt : actorManager.GetActiveComponents<BehaviourTreeComponent>())
		{
			if (bt)
			{
				bt->SetTargetID(activePlayer->GetID());
			}
		}

		CameraController* camera = combat ? combat->GetActiveCameraController(gameContext) : gameContext.mainCamera;
		if (camera)
		{
			if (combat)
			{
				combat->SetupCameraModes(gameContext, camera, activePlayer->GetComponent<SkinnedModelComponent>());
			}
			camera->RequestSwitch(CameraType::Spring);
			camera->ApplyRequest();
			if (auto* spring = dynamic_cast<SpringCameraMode*>(camera->GetCurrentCameraMode()))
			{
				spring->RecenterBehindActor();
			}
		}
	}

	if (gameContext.postProcessSystem)
	{
		gameContext.postProcessSystem->TriggerGlobalImpactPulse(0.012f, 0.08f, 0.28f, 0.25f);
	}
	actorManager.InvalidateComponentCache();
}

void MatchFlowControllerComponent::ResetMatch(GameContext& gameContext)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;
	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	PossessionControllerComponent* possession = FindPossessionController(m_owner, &actorManager);

	m_isPauseMenuOpen = false;
	gameContext.isSimulationPaused = false;

	// Hide pause, victory, and game over UI actors without destroying scene-authored widgets.
	HideAndCacheUIActor(actorManager, m_pauseBannerID, "PauseBanner", L"PauseBanner");
	HideAndCacheUIActor(actorManager, m_resumeButtonID, "ResumeButton", L"ResumeButton");
	HideAndCacheUIActor(actorManager, m_victoryBannerID, "VictoryBanner", L"VictoryBanner");
	HideAndCacheUIActor(actorManager, m_gameOverBannerID, "GameOverBanner", L"GameOverBanner");
	HideAndCacheUIActor(actorManager, m_retryButtonID, "RetryButton", L"RetryButton");
	HideAndCacheUIActor(actorManager, m_backToTitleButtonID, "BackToTitleButton", L"BackToTitleButton");

	m_isVictory = false;
	m_victoryTimer = 0.0f;
	m_isGameOver = false;
	m_gameOverTimer = 0.0f;
	m_hasPlayedIntro = false;
	gameContext.worldTimeScale = 1.0f;

	if (gameContext.postProcessSystem)
	{
		gameContext.postProcessSystem->ClearRuntimeOverride();
	}
	if (possession)
	{
		possession->ResetForScene(gameContext, gameContext.isPlaying);
	}
	if (AudioSystem* audio = AudioSystem::GetInstance())
	{
		audio->ResetAllDucking();
		audio->StopBGM(0.35f);
	}

	if (combat)
	{
		combat->PostSceneLoadInit(gameContext);
	}
	InitializeSceneUIAndSpawns(gameContext);

	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* actor = pair.second.get();
		if (!actor) continue;
		if (auto* enc = actor->GetComponent<EncounterTriggerComponent>())
		{
			enc->ResetEncounter();
		}
	}
	m_activeEncounterActorID = INVALID_ACTOR_ID;

	if (auto* flowComp = FindGameFlowComponent(m_owner, &actorManager))
	{
		flowComp->SetHasPlayedIntro(false);
	}

	ChangeFlowState(GameFlowState::Gameplay, gameContext);

	CameraController* camera = combat ? combat->GetActiveCameraController(gameContext) : gameContext.mainCamera;
	if (camera)
	{
		if (camera->GetSavedCameraType().has_value())
		{
			camera->RequestSwitch(*camera->GetSavedCameraType());
			camera->ApplyRequest();
		}
		camera->UpdateMouseMode();
	}
	if (combat)
	{
		combat->UpdateViewportCursorAndFocus(gameContext);
	}
}

void MatchFlowControllerComponent::InitializeSceneUIAndSpawns(GameContext& gameContext)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	HideAndCacheUIActor(actorManager, m_victoryBannerID, "VictoryBanner", L"VictoryBanner");
	HideAndCacheUIActor(actorManager, m_gameOverBannerID, "GameOverBanner", L"GameOverBanner");
	HideAndCacheUIActor(actorManager, m_backToTitleButtonID, "BackToTitleButton", L"BackToTitleButton");
	HideAndCacheUIActor(actorManager, m_retryButtonID, "RetryButton", L"RetryButton");
	HideAndCacheUIActor(actorManager, m_pauseBannerID, "PauseBanner", L"PauseBanner");
	HideAndCacheUIActor(actorManager, m_resumeButtonID, "ResumeButton", L"ResumeButton");
	m_isPauseMenuOpen = false;

	m_hasInitialPlayerSpawnPos = false;
	m_initialActorSpawnPositions.clear();

	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	Actor* startPlayer = combat ? combat->GetPlayerActor(actorManager) : actorManager.GetFirstActorByType(ActorType::Player);
	const ActorID playerID = startPlayer
		? startPlayer->GetID()
		: (combat ? combat->GetPlayerActorID() : INVALID_ACTOR_ID);

	if (startPlayer)
	{
		if (const auto* startTrans = startPlayer->GetComponent<TransformComponent>())
		{
			m_initialPlayerSpawnPos = startTrans->GetPosition();
			m_hasInitialPlayerSpawnPos = true;
		}
	}

	// Cache authored spawn positions for the starting player, standby Ghost, and every possessable vessel.
	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* actor = pair.second.get();
		if (!actor) continue;
		const bool isPlayerSide = (actor->GetID() == playerID) ||
			(actor->GetActorType() == ActorType::Ghost) ||
			(actor->GetComponent<PossessableComponent>() != nullptr);
		if (!isPlayerSide) continue;
		if (const auto* tr = actor->GetComponent<TransformComponent>())
		{
			m_initialActorSpawnPositions[actor->GetID()] = tr->GetPosition();
		}
	}

	actorManager.InvalidateComponentCache();
}

void MatchFlowControllerComponent::UpdatePauseMenu(GameContext& gameContext)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	bool shouldResume = false;
	bool shouldReturnTitle = false;

	// Manually drive UIComponent ticks for pause buttons while world simulation is frozen.
	if (Actor* resumeAct = actorManager.GetActor(m_resumeButtonID))
	{
		if (auto* btn = resumeAct->GetComponent<UIComponent>())
		{
			btn->SetVisible(true);
			btn->Update(gameContext.rawDeltaTime);
			if (btn->IsAnyButtonClicked()) shouldResume = true;
		}
	}
	if (Actor* backAct = actorManager.GetActor(m_backToTitleButtonID))
	{
		if (auto* btn = backAct->GetComponent<UIComponent>())
		{
			btn->SetVisible(true);
			btn->Update(gameContext.rawDeltaTime);
			if (btn->IsAnyButtonClicked()) shouldReturnTitle = true;
		}
	}

	if (shouldResume)
	{
		SetPauseMenuOpen(false, gameContext);
		return;
	}
	if (shouldReturnTitle)
	{
		SetPauseMenuOpen(false, gameContext);
		if (gameContext.sceneManager && !gameContext.sceneManager->IsTransitioning())
		{
			gameContext.sceneManager->LoadScene("TitleScene");
		}
	}
}

void MatchFlowControllerComponent::UpdateIntroState(GameContext& gameContext, float worldDt)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	m_flowTimer += worldDt;
	if (EncounterTriggerComponent* enc = FindActiveEncounter(actorManager, m_activeEncounterActorID))
	{
		enc->FreezeEncounterActors(gameContext);
	}
	else if (GameFlowStateMachineComponent* flowComp = FindGameFlowComponent(m_owner, &actorManager))
	{
		flowComp->FreezeBossAndPlayer(gameContext);
	}

	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	// Firmly hold the active player stationary in Idle pose while the intro cutscene plays.
	if (Actor* player = combat ? combat->GetPlayerActor(actorManager) : nullptr)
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

	CameraController* camera = combat ? combat->GetActiveCameraController(gameContext) : gameContext.mainCamera;
	if (!camera) return;

	if (auto* cinematic = dynamic_cast<CinematicMode*>(camera->GetCurrentCameraMode()))
	{
		float maxDur = 8.5f;
		if (EncounterTriggerComponent* enc = FindActiveEncounter(actorManager, m_activeEncounterActorID))
		{
			maxDur = enc->GetMaxDuration();
		}
		else if (GameFlowStateMachineComponent* flowComp = FindGameFlowComponent(m_owner, &actorManager))
		{
			maxDur = flowComp->GetIntroMaxDuration();
		}

		if (cinematic->IsFinished() || m_flowTimer >= maxDur)
		{
			if (EncounterTriggerComponent* enc = FindActiveEncounter(actorManager, m_activeEncounterActorID))
			{
				enc->EndEncounter(gameContext);
			}
			ChangeFlowState(GameFlowState::Gameplay, gameContext);
		}
	}
	else if (m_flowTimer >= 0.5f)
	{
		if (EncounterTriggerComponent* enc = FindActiveEncounter(actorManager, m_activeEncounterActorID))
		{
			enc->EndEncounter(gameContext);
		}
		ChangeFlowState(GameFlowState::Gameplay, gameContext);
	}
}

void MatchFlowControllerComponent::UpdateGameplayFlowChecks(GameContext& gameContext, float /*worldDt*/)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;

	PossessionControllerComponent* possession = FindPossessionController(m_owner, &actorManager);
	if (m_hasPlayedIntro || (possession && possession->IsGhost())) return;

	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	Actor* player = combat ? combat->GetPlayerActor(actorManager) : nullptr;
	if (!player || CombatModeComponent::IsActorGhostMode(player)) return;

	// Fallback to central GameFlowStateMachineComponent intro trigger when no EncounterTriggerComponent owns the enemy.
	GameFlowStateMachineComponent* flowComp = FindGameFlowComponent(m_owner, &actorManager);
	if (!flowComp || !flowComp->IsIntroCinematicEnabled()) return;

	Actor* enemy = combat ? combat->GetEnemyActor(actorManager) : nullptr;
	if (!enemy) return;
	if (auto* enemyEnc = enemy->GetComponent<EncounterTriggerComponent>(); enemyEnc && enemyEnc->IsEnabled()) return;

	TransformComponent* pTrans = player->GetComponent<TransformComponent>();
	TransformComponent* eTrans = enemy->GetComponent<TransformComponent>();
	if (!pTrans || !eTrans) return;

	DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - eTrans->GetPosition();
	diff.y = 0.0f;
	const float triggerDist = flowComp->GetBossIntroTriggerDistance();
	if (diff.LengthSquared() <= triggerDist * triggerDist)
	{
		ChangeFlowState(GameFlowState::Intro, gameContext);
	}
	else
	{
		if (auto* bt = enemy->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(true);
		}
	}
}

void MatchFlowControllerComponent::UpdateEndScreenFlow(GameContext& gameContext, float rawDt, float& timer, bool allowRetry)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;
	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);

	// Hold active player stationary while the Victory or GameOver overlay is presented.
	if (Actor* player = combat ? combat->GetPlayerActor(actorManager) : nullptr)
	{
		if (auto* bb = player->GetComponent<CombatBlackBoard>())
		{
			bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			bb->isAttacking = false;
			bb->isJumping = false;
			bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		}
		if (auto* rb = player->GetComponent<RigidBodyComponent>())
		{
			rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
		}
	}

	timer += rawDt;
	bool backToTitle = false;
	bool retryMatch = false;

	// Wait 2.0 seconds before revealing interactive buttons so combat clicks cannot skip the banner.
	if (timer >= 2.0f)
	{
		if (allowRetry)
		{
			if (Actor* retryActor = actorManager.GetActor(m_retryButtonID))
			{
				if (auto* retryComp = retryActor->GetComponent<UIComponent>())
				{
					retryComp->SetVisible(true);
					if (retryComp->IsAnyButtonClicked())
					{
						retryMatch = true;
					}
				}
			}
		}

		if (Actor* btnActor = actorManager.GetActor(m_backToTitleButtonID))
		{
			if (auto* btnComp = btnActor->GetComponent<UIComponent>())
			{
				btnComp->SetVisible(true);
				if (btnComp->IsAnyButtonClicked())
				{
					backToTitle = true;
				}
			}
		}

		if (timer >= 25.0f)
		{
			backToTitle = true;
		}
	}

	if (retryMatch)
	{
		if (gameContext.sceneManager)
		{
			if (!gameContext.sceneManager->IsTransitioning())
			{
				const std::string cur = gameContext.sceneManager->GetCurrentSceneName();
				gameContext.sceneManager->LoadScene(cur.empty() ? "GameScene" : cur);
			}
		}
		else
		{
			ResetMatch(gameContext);
		}
		return;
	}

	if (backToTitle && gameContext.sceneManager && !gameContext.sceneManager->IsTransitioning())
	{
		gameContext.sceneManager->LoadScene("TitleScene");
	}
}

void MatchFlowControllerComponent::EvaluateDeathsAndWinCondition(GameContext& gameContext, float worldDt)
{
	if (!gameContext.actorManager) return;
	ActorManager& actorManager = *gameContext.actorManager;
	CombatModeComponent* combat = FindCombatMode(m_owner, &actorManager);
	PossessionControllerComponent* possession = FindPossessionController(m_owner, &actorManager);

	const ActorID playerID = combat ? combat->GetPlayerActorID() : INVALID_ACTOR_ID;
	const ActorID enemyID = combat ? combat->GetEnemyActorID() : INVALID_ACTOR_ID;
	const bool isGhost = possession && possession->IsGhost();
	const ActorID soulActorID = possession ? possession->GetSoulActorID() : INVALID_ACTOR_ID;
	const ActorID possessPromptID = possession ? possession->GetPossessionSystem().GetPossessPromptID() : INVALID_ACTOR_ID;

	Actor* playerDiedActor = nullptr;
	std::vector<Actor*> enemyDiedActors;
	std::vector<ActorID> deadNonUiActorIDs;

	for (const auto& pair : actorManager.GetAllActors())
	{
		Actor* currentActor = pair.second.get();
		if (!currentActor) continue;

		auto* health = currentActor->GetComponent<HealthComponent>();
		if (health == nullptr || !health->isDead()) continue;

		if (currentActor->GetID() == playerID && !isGhost && !CombatModeComponent::IsActorGhostMode(currentActor))
		{
			playerDiedActor = currentActor;
		}
		else if (currentActor->GetID() == enemyID ||
			(currentActor->GetComponent<FactionComponent>() &&
			(currentActor->GetComponent<FactionComponent>()->GetFactionMask() & 2u) != 0u))
		{
			enemyDiedActors.push_back(currentActor);
		}
		else if (currentActor->GetID() != playerID &&
			currentActor->GetID() != soulActorID &&
			currentActor->GetActorType() != ActorType::Ghost &&
			currentActor->GetID() != m_victoryBannerID &&
			currentActor->GetID() != m_backToTitleButtonID &&
			currentActor->GetID() != m_gameOverBannerID &&
			currentActor->GetID() != m_retryButtonID &&
			currentActor->GetID() != m_pauseBannerID &&
			currentActor->GetID() != m_resumeButtonID &&
			currentActor->GetID() != possessPromptID &&
			currentActor->GetTag() != L"VictoryBanner" &&
			currentActor->GetTag() != L"BackToTitleButton" &&
			currentActor->GetTag() != L"GameOverBanner" &&
			currentActor->GetTag() != L"RetryButton" &&
			currentActor->GetTag() != L"PauseBanner" &&
			currentActor->GetTag() != L"ResumeButton" &&
			currentActor->GetTag() != L"PossessPrompt")
		{
			deadNonUiActorIDs.push_back(currentActor->GetID());
		}
	}

	for (ActorID deadID : deadNonUiActorIDs)
	{
		actorManager.DestroyID(deadID);
	}

	if (!enemyDiedActors.empty())
	{
		bool diedEnemyTriggersVictory = false;
		bool hasVictoryEncounterInScene = false;
		std::vector<Actor*> destroyedEnemies;

		for (Actor* enemyDiedActor : enemyDiedActors)
		{
			if (!enemyDiedActor) continue;
			// Let any actor with a Death combat state play its full death animation before despawning.
			if (auto* sm = enemyDiedActor->GetComponent<CombatStateMachineComponent>())
			{
				if (const StateConfig* deathCfg = sm->FindDeathConfig())
				{
					if (!sm->IsInDeathState())
					{
						sm->ChangeState(deathCfg->stateName, 0.12f);
						sm->ApplyPendingState();
						continue;
					}
					if (!sm->HasFinishedDeathAnimation())
					{
						continue;
					}
				}
			}

			if (auto* enc = enemyDiedActor->GetComponent<EncounterTriggerComponent>())
			{
				if (enc->IsTriggerVictoryOnDeath())
				{
					diedEnemyTriggersVictory = true;
					hasVictoryEncounterInScene = true;
				}
			}

			destroyedEnemies.push_back(enemyDiedActor);
			actorManager.DestroyID(enemyDiedActor->GetID());
		}

		if (!destroyedEnemies.empty())
		{
			// Determine whether any victory-flagged encounter exists and whether any living victory target remains.
			bool livingVictoryTriggerRemains = false;
			for (EncounterTriggerComponent* otherEnc : actorManager.GetActiveComponents<EncounterTriggerComponent>())
			{
				if (!otherEnc || !otherEnc->IsTriggerVictoryOnDeath()) continue;
				Actor* otherActor = otherEnc->GetOwner();
				if (!otherActor || !otherActor->IsActive()) continue;
				if (std::find(destroyedEnemies.begin(), destroyedEnemies.end(), otherActor) != destroyedEnemies.end()) continue;
				hasVictoryEncounterInScene = true;
				if (auto* hp = otherActor->GetComponent<HealthComponent>())
				{
					if (!hp->isDead())
					{
						livingVictoryTriggerRemains = true;
						break;
					}
				}
			}

			bool shouldTriggerVictory = false;
			if (hasVictoryEncounterInScene)
			{
				// Encounter maps only end when a victory-flagged enemy dies and no living victory-flagged enemy remains.
				shouldTriggerVictory = diedEnemyTriggersVictory && !livingVictoryTriggerRemains;
			}
			else if (combat && combat->ShouldTriggerVictoryWhenAllHostilesDie())
			{
				// Skirmish maps trigger victory once zero living hostile-faction actors remain.
				bool livingOpponentRemains = false;
				for (FactionComponent* faction : actorManager.GetActiveComponents<FactionComponent>())
				{
					if (!faction || (faction->GetFactionMask() & 2u) == 0u) continue;
					Actor* otherActor = faction->GetOwner();
					if (!otherActor || !otherActor->IsActive()) continue;
					if (std::find(destroyedEnemies.begin(), destroyedEnemies.end(), otherActor) != destroyedEnemies.end()) continue;
					if (auto* hp = otherActor->GetComponent<HealthComponent>())
					{
						if (!hp->isDead())
						{
							livingOpponentRemains = true;
							break;
						}
					}
				}
				shouldTriggerVictory = !livingOpponentRemains;
			}

			if (shouldTriggerVictory && m_flowState != GameFlowState::Victory)
			{
				ChangeFlowState(GameFlowState::Victory, gameContext);
			}
		}
	}

	// In RespawnOnDeath scenes, respawn cleanly in place instead of shattering the vessel or triggering GameOver.
	if (playerDiedActor != nullptr)
	{
		if (auto* flowComp = FindGameFlowComponent(m_owner, &actorManager); flowComp && flowComp->IsRespawnOnDeathEnabled())
		{
			RespawnPlayerInScene(gameContext);
			return;
		}
	}

	// Delegate player vessel death -> Ghost ejection (or no-vessels-left GameOver) to PossessionControllerComponent.
	if (possession)
	{
		Actor* enemy = combat ? combat->GetEnemyActor(actorManager) : nullptr;
		possession->UpdatePlayerDeathTransition(gameContext, playerDiedActor, enemy, worldDt);
	}
	else if (playerDiedActor != nullptr)
	{
		HandleSoulGameOver(gameContext);
	}
}

void MatchFlowControllerComponent::PrepareEndScreenActorAndCamera(GameContext& gameContext)
{
	ActorManager* actorManager = gameContext.actorManager;
	CombatModeComponent* combat = FindCombatMode(m_owner, actorManager);

	// Transition active player into Idle state, clear movement intent, and zero external impulses.
	if (actorManager && combat)
	{
		if (Actor* player = combat->GetPlayerActor(*actorManager))
		{
			if (auto* bb = player->GetComponent<CombatBlackBoard>())
			{
				bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
				bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
				bb->isAttacking = false;
				bb->isJumping = false;
				bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
				bb->currentStance = CombatStance::Idle;
			}
			if (auto* sm = player->GetComponent<CombatStateMachineComponent>())
			{
				sm->ChangeState("Idle", 0.15f);
				sm->ApplyPendingState();
			}
			else if (auto* animator = player->GetComponent<AnimatorComponent>())
			{
				if (animator->HasAnimation("Idle"))
				{
					animator->CrossfadeAnimation("Idle", 0.15f);
				}
			}
			if (auto* moveComp = player->GetComponent<CharacterMovementComponent>())
			{
				moveComp->ClearImpulse();
			}
			if (auto* rb = player->GetComponent<RigidBodyComponent>())
			{
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
			}
		}
	}

	// Disengage LockOn or Transit camera modes so camera returns smoothly to Spring mode.
	CameraController* camera = combat ? combat->GetActiveCameraController(gameContext) : gameContext.mainCamera;
	if (camera)
	{
		const std::optional<CameraType> activeType = camera->GetCurrentCameraType();
		if (activeType == CameraType::LockOn || activeType == CameraType::Transit)
		{
			camera->RequestSwitch(CameraType::Spring);
#if HEIN_WITH_EDITOR
			if (gameContext.isEditorApplication)
			{
				camera->ApplyRequest();
			}
#endif
		}
	}

	// Restore mouse cursor to absolute mode and ensure it is visible for end-screen UI interaction.
	if (combat)
	{
		combat->SetGameViewFocused(false);
		combat->UpdateViewportCursorAndFocus(gameContext);
	}
	gameContext.isGameViewFocused = false;
	::ClipCursor(nullptr);
#if HEIN_WITH_EDITOR
	ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
	ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
#endif
	::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
	try
	{
		DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
	}
	catch (...)
	{
	}
	while (ShowCursor(TRUE) < 0);
}

void MatchFlowControllerComponent::ActivateEndScreenBanner(
	ActorManager& actorManager,
	ActorID& cachedID,
	const std::string& actionId,
	const std::wstring& fallbackName,
	const std::string& text,
	const DirectX::SimpleMath::Vector4& color
)
{
	Actor* bannerActor = actorManager.GetActor(cachedID);
	if (!bannerActor)
	{
		bannerActor = UIComponent::FindActorByActionId(actorManager, actionId, fallbackName);
	}
	if (bannerActor)
	{
		bannerActor->SetVisible(true);
		bannerActor->SetActive(true);
		cachedID = bannerActor->GetID();
		if (auto* bannerComp = bannerActor->GetComponent<UIComponent>())
		{
			bannerComp->SetVisible(true);
		}
		return;
	}

	const std::wstring defaultFontPath = ResolveEndScreenFontPath();
	bannerActor = actorManager.CreateActor(fallbackName);
	cachedID = bannerActor->GetID();
	bannerActor->AddComponent<TransformComponent>();
	auto* bannerComp = bannerActor->AddComponent<UIComponent>();
	auto& elem = bannerComp->AddText(actionId, DirectX::SimpleMath::Vector2(284.634f, 171.203f), text, 1.26f);
	elem.layout.actionId = actionId;
	elem.layout.size = DirectX::SimpleMath::Vector2(710.0f, 129.0f);
	if (!defaultFontPath.empty())
	{
		elem.layout.fontPath = StringUtils::ToString(defaultFontPath);
	}
	if (auto* txt = std::get_if<UITextData>(&elem.data))
	{
		txt->color = color;
		txt->shadowColor = DirectX::SimpleMath::Vector4(0.0f, 0.0f, 0.0f, color.w * 0.85f);
		txt->drawShadow = true;
		txt->centered = false;
	}
	bannerActor->Start();
}

void MatchFlowControllerComponent::ActivateEndScreenButton(
	ActorManager& actorManager,
	ActorID& cachedID,
	const std::string& actionId,
	const std::wstring& fallbackName,
	const std::string& label,
	const DirectX::SimpleMath::Vector2& pos,
	const DirectX::SimpleMath::Vector2& size,
	bool showImmediately
)
{
	Actor* buttonActor = actorManager.GetActor(cachedID);
	if (!buttonActor)
	{
		buttonActor = UIComponent::FindActorByActionId(actorManager, actionId, fallbackName);
	}
	if (buttonActor)
	{
		buttonActor->SetVisible(true);
		buttonActor->SetActive(true);
		cachedID = buttonActor->GetID();
		if (auto* buttonComp = buttonActor->GetComponent<UIComponent>())
		{
			buttonComp->SetVisible(showImmediately);
		}
		return;
	}

	const std::wstring defaultFontPath = ResolveEndScreenFontPath();
	buttonActor = actorManager.CreateActor(fallbackName);
	cachedID = buttonActor->GetID();
	buttonActor->AddComponent<TransformComponent>();
	auto* buttonComp = buttonActor->AddComponent<UIComponent>();
	auto& elem = buttonComp->AddButton(actionId, pos, size, label);
	elem.layout.actionId = actionId;
	if (!defaultFontPath.empty())
	{
		elem.layout.fontPath = StringUtils::ToString(defaultFontPath);
	}
	if (auto* btn = std::get_if<UIButtonData>(&elem.data))
	{
		btn->fontScale = 0.57f;
		btn->drawBackgroundBox = false;
		btn->useOrnamentalGlow = true;
		btn->drawDiamonds = true;
	}
	buttonComp->SetVisible(showImmediately);
	auto* btnSound = buttonActor->AddComponent<SoundComponent>();
	btnSound->ApplyPreset("UIButton");
	buttonActor->Start();
}
}
