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
#include <unordered_map>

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

	struct GameSceneConfig
	{
		std::string sceneFileName = "GameScene.json";
		std::string sceneRelativePath = "Resources/Data/GameScene.json";
		std::wstring skyboxTexturePath = L"Resources/Textures/cloudyskybox.dds";
		bool triggerVictoryWhenAllHostilesDie = true;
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
	explicit GameScene(const GameSceneConfig& config = GameSceneConfig())
		: m_sceneConfig(config)
	{
	}

	void OnEnter(GameContext& gameContext) override;
	void OnExit(GameContext& gameContext) override;
	void Update(GameContext& gameContext) override;
	void Render(GameContext& gameContext) override;
	void SaveScene(GameContext& gameContext) override;

private:

	// --- ECS Update Pipeline Phases ---
	void ProcessInputPhase(GameContext& gameContext);
	void UpdateViewportCursorAndFocus(GameContext& gameContext);
	void UpdateGhostPossessionSystem(GameContext& gameContext, float rawDt, float worldDt);
	void SyncTransitCamera(GameContext& gameContext);
	void QueueSoulTetherVisuals(GameContext& gameContext);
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
	std::string SerializeSanitizedScene();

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
	bool IsMatchEnded() const { return m_flowState == GameFlowState::Victory || m_flowState == GameFlowState::GameOver || m_isVictory || m_isGameOver; }
	std::wstring ResolveEndScreenFontPath() const;
	void PrepareEndScreenActorAndCamera(GameContext& gameContext);
	void ActivateEndScreenBanner(
		GameContext& gameContext,
		HEIN::ActorID& bannerID,
		const wchar_t* bannerName,
		const char* fallbackText,
		const DirectX::SimpleMath::Vector4& fallbackColor,
		const std::wstring& defaultFontPath
	);
	void ActivateEndScreenButton(
		GameContext& gameContext,
		HEIN::ActorID& buttonID,
		const wchar_t* buttonName,
		const char* fallbackText,
		const DirectX::SimpleMath::Vector2& fallbackPos,
		const DirectX::SimpleMath::Vector2& fallbackSize,
		const std::wstring& defaultFontPath
	);
	void UpdateEndScreenFlow(GameContext& gameContext, float deltaTime, float& timer, bool allowRetry);
	void SetPauseMenuOpen(bool open, GameContext& gameContext);
	void UpdatePauseMenu(GameContext& gameContext);
	void RespawnPlayerInScene(GameContext& gameContext);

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
	float m_rawDeltaTime = 0.016f;
	float m_tetherPulseTime = 0.0f;
	float m_tetherVfxEmitTimer = 0.0f;
	HEIN::ActorID m_lastTetherVfxActorID = HEIN::INVALID_ACTOR_ID;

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
	bool m_isGameOver = false;
	float m_gameOverTimer = 0.0f;
	HEIN::ActorID m_victoryBannerID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_backToTitleButtonID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_retryButtonID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_gameOverBannerID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_pauseBannerID = HEIN::INVALID_ACTOR_ID;
	HEIN::ActorID m_resumeButtonID = HEIN::INVALID_ACTOR_ID;
	bool m_isPauseMenuOpen = false;
	DirectX::SimpleMath::Vector3 m_initialPlayerSpawnPos = DirectX::SimpleMath::Vector3::Zero;
	bool m_hasInitialPlayerSpawnPos = false;
	std::unordered_map<HEIN::ActorID, DirectX::SimpleMath::Vector3> m_initialActorSpawnPositions;

HEIN::ActorID m_gameManagerID = HEIN::INVALID_ACTOR_ID;
HEIN::ActorID m_activeEncounterActorID = HEIN::INVALID_ACTOR_ID;
float m_standingCameraHeight = 15.0f;
GameSceneConfig m_sceneConfig;
};
} // namespace HEIN

using HEIN::GameScene;
using HEIN::HitboxDebugScope;
