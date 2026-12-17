#pragma once
#include "../../External/Engine/Common/EngineTypes.h"
#include "../../External/Engine/Components/IComponent.h"
#include "Components/GameFlowStateMachineComponent.h"
#include "SimpleMath.h"
#include <string>
#include <unordered_map>

namespace HEIN
{
	class Actor;
	class ActorManager;

	/**
	 * @class MatchFlowControllerComponent
	 * @brief Owns match lifecycle (Intro cutscene, Gameplay, Pause Menu, Victory, GameOver),
	 * end-screen/pause banners & debounced button actions, death evaluation, player respawn, and match reset.
	 */
	class MatchFlowControllerComponent : public IComponent
	{
	public:
		explicit MatchFlowControllerComponent(Actor* owner);
		~MatchFlowControllerComponent() override = default;

		TickPhase GetTickPhase() const noexcept override { return TickPhase::Default; }
		bool TickWhilePaused() const noexcept override { return true; }

		void Start() override;
		void Update(float deltaTime) override;
		void LateUpdate(float deltaTime) override;
		void OnInspectorGUI(GameContext& gameContext) override;
		std::string GetComponentName() const override { return "MatchFlowControllerComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;

		GameFlowState GetFlowState() const noexcept { return m_flowState; }
		bool IsVictory() const noexcept { return m_isVictory; }
		bool IsGameOver() const noexcept { return m_isGameOver; }
		bool IsMatchEnded() const noexcept { return m_isVictory || m_isGameOver; }
		bool IsPauseMenuOpen() const noexcept { return m_isPauseMenuOpen; }
		ActorID GetActiveEncounterActorID() const noexcept { return m_activeEncounterActorID; }

		void NotifyEncounterTriggered(ActorID encounterOwnerID);
		void ChangeFlowState(GameFlowState newState, GameContext& gameContext);
		void SetPauseMenuOpen(bool open, GameContext& gameContext);
		void TriggerVictory(GameContext& gameContext);
		void TriggerGameOver(GameContext& gameContext);
		void HandleSoulGameOver(GameContext& gameContext);
		void RespawnPlayerInScene(GameContext& gameContext);
		void ResetMatch(GameContext& gameContext);

	private:
		void InitializeSceneUIAndSpawns(GameContext& gameContext);
		void UpdatePauseMenu(GameContext& gameContext);
		void UpdateIntroState(GameContext& gameContext, float worldDt);
		void UpdateGameplayFlowChecks(GameContext& gameContext, float worldDt);
		void UpdateEndScreenFlow(GameContext& gameContext, float rawDt, float& timer, bool allowRetry);
		void EvaluateDeathsAndWinCondition(GameContext& gameContext, float worldDt);
		void PrepareEndScreenActorAndCamera(GameContext& gameContext);
		void ActivateEndScreenBanner(
			ActorManager& actorManager,
			ActorID& cachedID,
			const std::string& actionId,
			const std::wstring& fallbackName,
			const std::string& text,
			const DirectX::SimpleMath::Vector4& color
		);
		void ActivateEndScreenButton(
			ActorManager& actorManager,
			ActorID& cachedID,
			const std::string& actionId,
			const std::wstring& fallbackName,
			const std::string& label,
			const DirectX::SimpleMath::Vector2& pos,
			const DirectX::SimpleMath::Vector2& size,
			bool showImmediately
		);

		GameFlowState m_flowState = GameFlowState::Gameplay;
		float m_flowTimer = 0.0f;
		float m_victoryTimer = 0.0f;
		float m_gameOverTimer = 0.0f;
		bool m_hasPlayedIntro = false;
		bool m_isVictory = false;
		bool m_isGameOver = false;
		bool m_isPauseMenuOpen = false;
		ActorID m_activeEncounterActorID = INVALID_ACTOR_ID;

		ActorID m_victoryBannerID = INVALID_ACTOR_ID;
		ActorID m_gameOverBannerID = INVALID_ACTOR_ID;
		ActorID m_backToTitleButtonID = INVALID_ACTOR_ID;
		ActorID m_retryButtonID = INVALID_ACTOR_ID;
		ActorID m_pauseBannerID = INVALID_ACTOR_ID;
		ActorID m_resumeButtonID = INVALID_ACTOR_ID;

		DirectX::SimpleMath::Vector3 m_initialPlayerSpawnPos = DirectX::SimpleMath::Vector3::Zero;
		bool m_hasInitialPlayerSpawnPos = false;
		std::unordered_map<ActorID, DirectX::SimpleMath::Vector3> m_initialActorSpawnPositions;
	};
}
