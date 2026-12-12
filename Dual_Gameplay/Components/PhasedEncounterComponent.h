#pragma once
#include "SimpleMath.h"
#include "SpriteBatch.h"
#include "SpriteFont.h"
#include "BehaviourTreeComponent.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/Message/IObserver.h"
#include <memory>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace HEIN
{
	class ActorManager;

	enum class PhaseGoalKind : int
	{
		None = 0,
		PossessVessel = 1,
		Move = 2,
		Sprint = 3,
		Jump = 4,
		Dodge = 5,
		Attack = 6,
		Block = 7,
		PerfectParry = 8,
		GuardCounter = 9,
		SoulSling = 10,
		NearMissSling = 11,
		DefeatSpawnedEnemies = 12,
		RegisterAllVessels = 13
	};

	struct PhaseGoalSpec
	{
		std::string label;
		PhaseGoalKind kind = PhaseGoalKind::None;
		int targetCount = 1;
		int currentCount = 0;
		bool completed = false;
	};

	struct PhaseSpawnEntry
	{
		std::string prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		std::string spawnPointName;
		DirectX::SimpleMath::Vector3 spawnPosition = DirectX::SimpleMath::Vector3::Zero;
		float spawnYawDegrees = 0.0f;
		float minDistanceFromPlayer = 75.0f;
		float scaleMultiplier = 1.0f;
		float maxHealth = 100.0f;
		EnemyAIProfile aiProfile = EnemyAIProfile::FullCombat;
		bool nonLethalCombat = false;
		bool nonLethalOutgoing = false;
		float outgoingDamageMultiplier = 1.0f;
		bool hasMultiParryStagger = false;
		int parriesRequiredForStagger = 2;
		float aggroRange = 95.0f;
	};

	struct EncounterPhaseSpec
	{
		std::string phaseTitle;
		std::string startCalloutTitle;
		std::string startCalloutDetail;
		std::string completeCalloutTitle;
		std::string completeCalloutDetail;
		bool clearPreviousPhaseSpawns = true;
		float postCompleteDelay = 1.6f;
		std::vector<PhaseGoalSpec> goals;
		std::vector<PhaseSpawnEntry> spawns;
	};

	// Generic data-driven phase director that observes player actions via Messenger,
	// renders a compact checklist HUD, and spawns configured enemy prefabs phase by phase.
	class PhasedEncounterComponent : public IComponent, public IObserver
	{
	private:
		static constexpr float kRefWidth = 1280.0f;
		static constexpr float kRefHeight = 720.0f;

		std::vector<EncounterPhaseSpec> m_phases;
		std::vector<ActorID> m_activeSpawnedIDs;
		int m_currentPhaseIndex = 0;
		bool m_phaseStarted = false;
		bool m_waitingAdvance = false;
		float m_advanceTimer = 0.0f;
		bool m_allPhasesCompleted = false;
		bool m_enabled = true;
		bool m_showChecklistHUD = true;
		bool m_isMovingObserved = false;
		bool m_isGhostObserved = true;
		bool m_isGameplayActive = false;
		ActorID m_observedPlayerID = INVALID_ACTOR_ID;
		ActorID m_registeredActorID = INVALID_ACTOR_ID;

		std::string m_completedBannerText = "N O R T H   A R C H W A Y   O P E N";
		std::string m_titleFontPath = "Resources/Font/Cinzel-Bold.spritefont";
		std::string m_bodyFontPath = "Resources/Font/SegoeUI_18.spritefont";
		std::vector<std::string> m_fallbackSpawnPointNames = {
			"TrainingSpawnPoint_North",
			"TrainingSpawnPoint_West",
			"TrainingSpawnPoint_East"
		};
		float m_hudFadeAlpha = 0.0f;
		ID3D11Device* m_cachedDevice = nullptr;
		std::shared_ptr<DirectX::SpriteFont> m_titleFont;
		std::shared_ptr<DirectX::SpriteFont> m_bodyFont;

		void SyncMessengerRegistration(ActorID targetActorID);
		void IncrementGoalsByKind(PhaseGoalKind kind);
		void DespawnActiveEnemies(ActorManager& actorManager);
		DirectX::SimpleMath::Vector3 ResolveSafeSpawnPosition(
			ActorManager& actorManager,
			Actor* playerActor,
			const PhaseSpawnEntry& entry,
			const std::vector<DirectX::SimpleMath::Vector3>& alreadyChosenPositions
		) const;
		void SpawnPhaseEnemies(GameContext& gameContext, ActorManager& actorManager, Actor* playerActor, const EncounterPhaseSpec& phase);
		void EmitCallout(ActorManager& actorManager, const std::string& title, const std::string& detail, const DirectX::SimpleMath::Vector4& accent, float duration);
		bool AreCurrentPhaseGoalsComplete(ActorManager& actorManager) const;

	public:
		PhasedEncounterComponent(Actor* owner);
		~PhasedEncounterComponent() override;

		std::string GetComponentName() const override { return "PhasedEncounterComponent"; }
		bool Is2D() const override { return true; }

		void Start() override;
		void Update(float /*deltaTime*/) override {}
		void Draw(
			GameContext& /*gameContext*/,
			const DirectX::SimpleMath::Matrix& /*world*/,
			const DirectX::SimpleMath::Matrix& /*view*/,
			const DirectX::SimpleMath::Matrix& /*proj*/
		) override {}
		void Draw2D(GameContext& gameContext) override;

		void OnMessageAccepted(Message::MessageID messageID) override;
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

		// Advances active phase objectives, triggers callouts, and spawns phase enemies cleanly.
		void UpdateDirector(
			GameContext& gameContext,
			ActorManager& actorManager,
			Actor* playerActor,
			bool isGhost,
			bool isGameplayActive,
			float deltaTime
		);

		void ApplyDefaultTrainingPhases();
		void ResetProgress(ActorManager* actorManager = nullptr);

		bool IsEnabled() const noexcept { return m_enabled; }
		void SetEnabled(bool enabled) noexcept { m_enabled = enabled; }
		int GetCurrentPhaseIndex() const noexcept { return m_currentPhaseIndex; }
		bool AreAllPhasesCompleted() const noexcept { return m_allPhasesCompleted; }
	};
}
