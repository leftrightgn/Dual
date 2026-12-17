#pragma once
#include "../../External/Engine/Common/EngineTypes.h"
#include "../../External/Engine/Components/IComponent.h"
#include "SimpleMath.h"
#include <string>

namespace HEIN
{
	class Actor;
	class ActorManager;
	class CameraController;
	class SkinnedModelComponent;

	enum class HitboxDebugScope : int
	{
		Off = 0,
		ActiveAttacksOnly = 1,
		AllColliders = 2
	};

	/**
	 * @class CombatModeComponent
	 * @brief Owns gameplay actor bootstrap (player/ghost/dormant vessels/enemies/weapons/terrain),
	 * camera mode registration & input routing, viewport cursor/focus management, encounter/portal/director
	 * updates, and editor hitbox debug visualization.
	 */
	class CombatModeComponent : public IComponent
	{
	public:
		explicit CombatModeComponent(Actor* owner);
		~CombatModeComponent() override;

		TickPhase GetTickPhase() const noexcept override { return TickPhase::Intent; }
		bool TickWhilePaused() const noexcept override { return true; }

		void Start() override;
		void Update(float deltaTime) override;
		void LateUpdate(float deltaTime) override;
		void Draw(
			GameContext& gameContext,
			const DirectX::SimpleMath::Matrix& world,
			const DirectX::SimpleMath::Matrix& view,
			const DirectX::SimpleMath::Matrix& proj
		) override;
		bool Is2D() const override { return true; }
		void Draw2D(GameContext& gameContext) override;
		void OnInspectorGUI(GameContext& gameContext) override;
		std::string GetComponentName() const override { return "CombatModeComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;

		// Scene initialization & actor resolution
		void PostSceneLoadInit(GameContext& gameContext);
		void SetupCameraModes(GameContext& gameContext, CameraController* cameraComp, SkinnedModelComponent* playerModel);
		void UpdateViewportCursorAndFocus(GameContext& gameContext);
		void UpdateTargetPosition(ActorManager& actorManager);

		Actor* GetPlayerActor(ActorManager& actorManager);
		Actor* GetEnemyActor(ActorManager& actorManager);
		CameraController* GetActiveCameraController(GameContext& gameContext);

		ActorID GetPlayerActorID() const noexcept { return m_playerID; }
		void SetPlayerActorID(ActorID id) noexcept { m_playerID = id; }
		ActorID GetEnemyActorID() const noexcept { return m_enemyID; }
		void SetEnemyActorID(ActorID id) noexcept { m_enemyID = id; }

		bool IsGameViewFocused() const noexcept { return m_isGameViewFocused; }
		void SetGameViewFocused(bool focused) noexcept { m_isGameViewFocused = focused; }
		bool ShouldTriggerVictoryWhenAllHostilesDie() const noexcept { return m_triggerVictoryWhenAllHostilesDie; }
		void SetTriggerVictoryWhenAllHostilesDie(bool enabled) noexcept { m_triggerVictoryWhenAllHostilesDie = enabled; }
		HitboxDebugScope GetHitboxDebugScope() const noexcept { return m_hitboxDebugScope; }

		static bool IsActorGhostMode(Actor* actor);

	private:
		void FinalizePostStart(ActorManager& actorManager);
		void RouteCameraAndPlayerInput(GameContext& gameContext, float rawDt);
		void UpdateWorldGameplayDirectors(GameContext& gameContext, float worldDt);

		bool m_triggerVictoryWhenAllHostilesDie = true;

		ActorID m_playerID = INVALID_ACTOR_ID;
		ActorID m_enemyID = INVALID_ACTOR_ID;
		ActorID m_cameraID = INVALID_ACTOR_ID;

		DirectX::SimpleMath::Vector3 m_targetPos = DirectX::SimpleMath::Vector3::Zero;
		float m_standingCameraHeight = 15.0f;

		bool m_isGameViewFocused = false;
		bool m_wasGameViewFocused = false;
		bool m_focusJustAcquired = false;
		bool m_needsPostStartFinalize = true;

		HitboxDebugScope m_hitboxDebugScope = HitboxDebugScope::Off;
	};
}
