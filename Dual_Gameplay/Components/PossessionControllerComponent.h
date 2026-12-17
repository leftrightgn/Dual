#pragma once
#include "../../External/Engine/Common/EngineTypes.h"
#include "../../External/Engine/Components/IComponent.h"
#include "Systems/PossessionSystem.h"
#include <string>

namespace HEIN
{
	class Actor;
	class ActorManager;

	/**
	 * @class PossessionControllerComponent
	 * @brief ECS gameplay wrapper around PossessionSystem that drives Soul Slingshot input,
	 * slow-mo world time dilation, TransitCameraMode framing sync, Soul Tether ribbon VFX,
	 * Soul Realm post-processing overrides, HUD/Hint state publishing, and Ghost death-ejection.
	 */
	class PossessionControllerComponent : public IComponent
	{
	public:
		explicit PossessionControllerComponent(Actor* owner);
		~PossessionControllerComponent() override;

		TickPhase GetTickPhase() const noexcept override { return TickPhase::Intent; }

		void Start() override;
		void Update(float deltaTime) override;
		void LateUpdate(float deltaTime) override;
		void OnInspectorGUI(GameContext& gameContext) override;
		std::string GetComponentName() const override { return "PossessionControllerComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;

		void ResetForScene(GameContext& gameContext, bool isPlaying);
		void RegisterVessel(Actor* vessel);
		bool IsGhost() const noexcept { return m_possessionSystem.IsGhost(); }
		bool IsDying() const noexcept { return m_possessionSystem.IsDying(); }
		bool IsSlingshotActive() const noexcept { return m_possessionSystem.IsSlingshotActive(); }
		ActorID GetSoulActorID() const noexcept { return m_possessionSystem.GetVisualState().soulActorID; }
		PossessionSystem& GetPossessionSystem() noexcept { return m_possessionSystem; }

		void SyncTransitCamera(GameContext& gameContext);
		void QueueSoulTetherVisuals(GameContext& gameContext);
		void UpdatePlayerDeathTransition(GameContext& gameContext, Actor* dyingPlayer, Actor* enemyActor, float worldDt);

	private:
		void EnsureSoulSlingHudAndHints(GameContext& gameContext);

		PossessionSystem m_possessionSystem;
		float m_tetherPulseTime = 0.0f;
		float m_tetherVfxEmitTimer = 0.0f;
		ActorID m_lastTetherVfxActorID = INVALID_ACTOR_ID;
	};
}
