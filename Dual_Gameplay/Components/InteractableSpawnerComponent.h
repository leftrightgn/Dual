#pragma once
#include "SimpleMath.h"
#include "SpriteBatch.h"
#include "SpriteFont.h"
#include "BehaviourTreeComponent.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <memory>
#include <string>
#include <vector>

namespace HEIN
{
	class ActorManager;

	// Generic proximity-interactable prefab spawner usable on any statue, shrine, altar, or lever actor.
	class InteractableSpawnerComponent : public IComponent
	{
	private:
		static constexpr float kRefWidth = 1280.0f;
		static constexpr float kRefHeight = 720.0f;

		std::string m_prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		std::string m_spawnPointName = "TrainingSpawnPoint_North";
		DirectX::SimpleMath::Vector3 m_spawnOffset = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 40.0f);
		std::string m_promptLabel = "[R] SUMMON OPPONENT";
		std::string m_fullLabel = "MAX OPPONENTS ACTIVE";
		std::string m_spriteFontPath = "Resources/Font/Cinzel-Bold.spritefont";

		float m_interactRadius = 32.0f;
		float m_promptRadius = 85.0f;
		int m_maxActiveSpawns = 3;
		float m_cooldownSeconds = 1.0f;
		float m_scaleMultiplier = 1.0f;
		float m_spawnMaxHealth = 85.0f;
		EnemyAIProfile m_aiProfile = EnemyAIProfile::FullCombat;
		float m_outgoingDamageMultiplier = 0.75f;
		bool m_nonLethalOutgoing = false;
		float m_aggroRange = 240.0f;
		bool m_enabled = true;

		DirectX::SimpleMath::Vector3 m_labelWorldOffset = DirectX::SimpleMath::Vector3(0.0f, 27.0f, 0.0f);
		DirectX::SimpleMath::Vector4 m_labelTint = DirectX::SimpleMath::Vector4(0.96f, 0.88f, 0.64f, 1.0f);

		std::vector<ActorID> m_spawnedIDs;
		float m_cooldownTimer = 0.0f;
		float m_labelAlpha = 0.0f;
		float m_pulseTime = 0.0f;
		bool m_playerInInteractRange = false;
		int m_liveSpawnCount = 0;

		ID3D11Device* m_cachedDevice = nullptr;
		std::shared_ptr<DirectX::SpriteFont> m_font;

		void PruneDeadSpawns(ActorManager& actorManager);
		DirectX::SimpleMath::Vector3 ResolveSpawnPosition(ActorManager& actorManager, int spawnSlotIndex) const;
		Actor* SpawnConfiguredPrefab(GameContext& gameContext, ActorManager& actorManager, Actor* playerActor);

	public:
		InteractableSpawnerComponent(Actor* owner);
		~InteractableSpawnerComponent() override = default;

		std::string GetComponentName() const override { return "InteractableSpawnerComponent"; }
		bool Is2D() const override { return true; }

		void Start() override;
		void Update(float deltaTime) override;
		void Draw(
			GameContext& /*gameContext*/,
			const DirectX::SimpleMath::Matrix& /*world*/,
			const DirectX::SimpleMath::Matrix& /*view*/,
			const DirectX::SimpleMath::Matrix& /*proj*/
		) override {}
		void Draw2D(GameContext& gameContext) override;

		void UpdateInteractable(
			GameContext& gameContext,
			ActorManager& actorManager,
			Actor* playerActor,
			bool isPlaying
		);

		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;
	};
}
