#pragma once
#include "../../External/Engine/BehaviourTree/BTNode.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/DebugingTools/GenericNodeGraphView.h"
#include <functional>
#include <vector>

namespace HEIN
{
	// Generic serialized AI tree preset so any combat actor can switch between full boss/minion AI and sparring roles.
	enum class EnemyAIProfile : int
	{
		FullCombat = 0,
		TelegraphedSparring = 1,
		ThreatLaneSentry = 2,
		BeginnerDummy = 3
	};
	/**
	 * @class BehaviourTreeComponent
	 * @brief Acts as the "Brain" of the AI, executing a hierarchical set of conditions and tasks (Behaviour Tree).
	 * 
	 * ARCHITECTURE & DATA FLOW:
	 * Evaluates the AI logic by traversing the tree from the root node downward every tick (e.g., FactionComponent -> BlackBoard -> BTSelector -> Sequences -> Action Nodes).
	 * 
	 * DECOUPLING & BLACKBOARD USAGE:
	 * The Behaviour Tree does not manage physics or animation states directly. Instead, Action Nodes within the tree 
	 * communicate via the `CombatBlackBoard`. The BT reads environmental data (like distance to target calculated by FactionComponent)
	 * and writes intent vectors and states. The FSM (CombatStateMachineComponent) then consumes the Blackboard state 
	 * to drive actual movement and attacks.
	 */
	class BehaviourTreeComponent : public IComponent
	{
	private:
		/// @brief The root node of this actor's behaviour tree.
		std::unique_ptr<BTNode> m_rootNode;

		/// @brief Pointer to the actor manager for looking up other entities in the world.
		HEIN::ActorManager* m_actorManager;

		/// @brief The ID of the target actor (e.g. the player) this AI is focusing on.
		HEIN::ActorID m_targetID;

		bool m_showNodeEditor = false;
		GenericNodeGraphView m_nodeGraphView;

#if HEIN_WITH_EDITOR
		struct CachedBTNodeEntry
		{
			const BTNode* node = nullptr;
			size_t graphNodeIndex = 0;
			int incomingLinkIndex = -1;
		};
		GenericGraphDesc m_cachedGraphDesc;
		std::vector<CachedBTNodeEntry> m_cachedNodeEntries;
		const BTNode* m_cachedRootPtr = nullptr;
		bool m_nodeGraphDirty = true;

		void RebuildNodeGraphTopology();
		void UpdateNodeGraphRuntimeState();
#endif
		void InvalidateNodeGraph()
		{
#if HEIN_WITH_EDITOR
			m_nodeGraphDirty = true;
			m_cachedRootPtr = nullptr;
#endif
		}

	public:
		using DefaultAIInitializer = std::function<void(Actor*, ActorManager*, ActorID)>;
		static void SetDefaultInitializer(DefaultAIInitializer initializer) { s_defaultInitializer = std::move(initializer); }

	private:
		inline static DefaultAIInitializer s_defaultInitializer = nullptr;

	public:
		void EnsureInitialized();
		void RenderNodeGraph();
		BehaviourTreeComponent(Actor* owner);

		/**
		 * @brief Initializes the component with a behaviour tree and its target.
		 * @param root The root node of the behaviour tree to execute.
		 * @param manager The actor manager used to find other entities.
		 * @param targetID The specific ActorID this AI will track or attack.
		 */
		void Initialize(
			std::unique_ptr<BTNode> root,
			HEIN::ActorManager* manager,
			HEIN::ActorID targetID
		);

		void SetTargetID(HEIN::ActorID targetID) { m_targetID = targetID; }
		HEIN::ActorID GetTargetID() const { return m_targetID; }

		// Remap AI target ID if cloned together; otherwise clear so AI re-acquires cleanly
		void RemapActorReferences(const ActorRemapTable& remap) override
		{
			m_targetID = remap.HasID(m_targetID) ? remap.RemapID(m_targetID) : HEIN::INVALID_ACTOR_ID;
		}

		void Start() override;
		
		/**
		 * @brief Evaluates the behaviour tree every frame.
		 * @param deltaTime Time elapsed since the last frame.
		 */
		bool m_hasSetSpawnPosition = false;
		DirectX::SimpleMath::Vector3 m_spawnPosition = DirectX::SimpleMath::Vector3::Zero;
		float m_aggroRange = 80.0f;
		EnemyAIProfile m_aiProfile = EnemyAIProfile::FullCombat;
		bool m_isPaused = false;

		EnemyAIProfile GetAIProfile() const noexcept { return m_aiProfile; }
		void SetAIProfile(EnemyAIProfile profile) noexcept { m_aiProfile = profile; }
		void SetPaused(bool paused) { m_isPaused = paused; }
		bool IsPaused() const { return m_isPaused; }



		void Update(float deltaTime) override;
		void LateUpdate(float deltaTime) override;
		TickPhase GetTickPhase() const noexcept override { return TickPhase::Intent; }

		std::string GetComponentName() const override { return "BehaviourTreeComponent"; }
		void OnInspectorGUI(GameContext& gamecontext) override;
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
	};
}