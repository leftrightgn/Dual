//--------------------------------------------------------------------------------------
// File: GameScene.h
// Author: HEIN SOE KHANT
//--------------------------------------------------------------------------------------
#pragma once
#include "pch.h"
#include "../../External/Engine/DebugingTools/DebugDisplayController.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Scene/IScene.h"
#include "../../External/Engine/Scene/SceneWorld.h"

#include "../../Components/GameFlowStateMachineComponent.h"
#include "../../Components/EncounterTriggerComponent.h"
#include "../../Systems/PossessionSystem.h"

namespace HEIN
{
	class CameraController;
	class SkinnedModelComponent;

	enum class HitboxDebugScope
	{
		Off = 0,
		ActiveAttacksOnly = 1,
		AllColliders = 2
	};

	/**
	 * @class GameScene
	 * @brief Coordinates the gameplay world, executing ECS pipeline phases.
	 * 
	 * Orchestrates entity lifecycles, physics simulation, camera tracking,
	 * and rendering passes through clean system phases.
	 */
	class GameScene : public IScene
{
public:

	void OnEnter(GameContext& gameContext) override;
	void OnExit(GameContext& gameContext) override;
	void Update(GameContext& gameContext) override;
	void Render(GameContext& gameContext) override;
	void SaveScene(GameContext& gameContext) override;

private:

	// --- ECS Update Pipeline Phases ---
	void ProcessInputPhase(GameContext& gameContext);
	void UpdateViewportCursorAndFocus(GameContext& gameContext);
	void UpdateGhostPossessionSystem(GameContext& gameContext);
	void UpdateEncounterTriggersAndLockOn(GameContext& gameContext, float deltaTime);
	void ProcessSimulationPhase(GameContext& gameContext, float deltaTime);
	void ProcessLifecyclePhase(GameContext& gameContext, float deltaTime);

	// --- Render Pipeline Phases ---
	void RenderShadowPhase(GameContext& gameContext, ID3D11DeviceContext* context);
	void RenderMainPassPhase(GameContext& gameContext, ID3D11DeviceContext* context, const DirectX::SimpleMath::Matrix& view);

	// --- Editor & Scene Management ---
	void OpenEditor();
	void UnloadEditor(GameContext& gameContext);
	void HandleEditorActions(GameContext& gameContext);
	void LoadSceneData(GameContext& gameContext);

	// --- Entity & Component Accessors ---
	float GetDeathAnimDuration() const { return m_possessionSystem.GetDeathAnimDuration(); }
	void SetDeathAnimDuration(float duration) { m_possessionSystem.SetDeathAnimDuration(duration); }
	HEIN::Actor* GetPlayerActor();
	HEIN::Actor* GetEnemyActor();
	HEIN::CameraController* GetActiveCameraController(GameContext& gameContext);

	// --- Setup Helpers ---
	void SetupCameraModes(GameContext& gameContext, HEIN::CameraController* cameraComp, HEIN::SkinnedModelComponent* modelPointer);
	void PostSceneLoadInit(GameContext& gameContext);
	void TriggerVictory(GameContext& gameContext);
	void TriggerGameOver(GameContext& gameContext);
	void ChangeFlowState(GameFlowState newState, GameContext& gameContext);
	void ResetMatch(GameContext& gameContext);

	HEIN::GameFlowStateMachineComponent* GetGameFlowComponent();
	HEIN::EncounterTriggerComponent* GetActiveEncounterComponent();

private:

	// Engine-level simulation and rendering world bundle (Actors, Physics, Colliders, Damage, Shadows, PostProcess, Skybox)
	HEIN::SceneWorld m_sceneWorld;
	std::unique_ptr<HEIN::Skybox>& m_skybox = m_sceneWorld.skybox;
	HEIN::ActorManager& m_actorManager = m_sceneWorld.actorManager;
	HEIN::ShadowSystem& m_shadowSystem = m_sceneWorld.shadowSystem;
	HEIN::PostProcessSystem& m_postProcessSystem = m_sceneWorld.postProcessSystem;

	DirectX::SimpleMath::Matrix m_proj;
	DirectX::SimpleMath::Matrix m_world;

	DirectX::SimpleMath::Vector3 m_targetPos;
	DirectX::SimpleMath::Vector3 m_springEyePos;

	// Cached Entity IDs for quick O(1) lookup
	HEIN::ActorID m_playerID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_enemyID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_cameraID = HEIN::INVALID_ACTOR_ID;

	HEIN::PossessionSystem m_possessionSystem;

	std::unique_ptr<HEIN::DebugDisplayController> m_debugDisplay;
	bool m_isPlaying = true;
	HitboxDebugScope m_hitboxDebugScope = HitboxDebugScope::Off;

	// Elden Ring Camera Features
	float m_manualUnlockCooldown = 0.0f;
	bool m_isGameViewFocused = false;
	bool m_wasGameViewFocused = false;
	bool m_focusJustAcquired = false;

	// Game Flow State Machine
	GameFlowState m_flowState = GameFlowState::Gameplay;
	float m_flowTimer = 0.0f;
	bool m_hasPlayedIntro = false;
	bool m_isVictory = false;
	float m_victoryTimer = 0.0f;
	HEIN::ActorID m_victoryBannerID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_backToTitleButtonID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_retryButtonID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_gameOverBannerID = HEIN::INVALID_ACTOR_ID;

HEIN::ActorID m_gameManagerID = HEIN::INVALID_ACTOR_ID;
HEIN::ActorID m_activeEncounterActorID = HEIN::INVALID_ACTOR_ID;
float m_standingCameraHeight = 15.0f;
};
} // namespace HEIN

using HEIN::GameScene;
using HEIN::HitboxDebugScope;
