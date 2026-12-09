#pragma once
#include "States/CombatStates.h"
#include "../../External/Engine/Common/Event.h"
#include "../../External/Engine/Common/json.hpp"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Message/IObserver.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/DebugingTools/GenericNodeGraphView.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace HEIN
{
	class Actor;
	class ICombatState;
	struct CombatBlackBoard;
	class HealthComponent;
	class FactionComponent;

	/**
	 * @class CombatStateMachineComponent
	 * @brief Component responsible for managing and executing combat states for an Actor.
	 * 
	 * DESIGN DECISION: the architecture decouples the FSM into its own component rather than embedding it 
	 * inside PlayerInputComponent or BehaviourTreeComponent. This allows both player-controlled 
	 * avatars and AI-driven enemies to share the exact same animation chaining, hit-frame logic, 
	 * and state transitions.
	 * 
	 * The state machine relies on a 200ms input buffering window (`m_messageBuffer`). 
	 * PURPOSE: Human reaction time and animation locks make frame-perfect inputs frustrating. 
	 * Buffering inputs ensures that if a player presses "Attack" or "Dodge" right before the 
	 * current animation ends, the action will chain seamlessly rather than being ignored.
	 * 
	 * COMBO CHAINING: Attack sequences rely on tight time windows (e.g. Stage 1 to Stage 2). 
	 * The buffer queue is polled continuously during these valid windows. If a mapped transition 
	 * exists (like ACTION_ATTACK -> OneHandAttackState) and an input was buffered, the state 
	 * automatically advances without dropping the combo flow.
	 */
	class CombatStateMachineComponent : public IComponent, public IObserver
	{
	private:
		/// @brief The currently active combat state.
		ICombatState* m_currentState = nullptr;
		
		/// @brief The next state to transition to, queued up for processing.
		ICombatState* m_pendingState = nullptr;

		float m_pendingBlendDuration = 0.2f;

		std::string m_currentStateName = "Idle";
		std::string m_defaultStateName = "Idle";
		/// @brief A map of all available states, keyed by their string name.
		std::unordered_map<std::string, std::unique_ptr<ICombatState>> m_states;

		std::unordered_map<std::string, StateConfig> m_stateConfigs;

		/// @brief Buffer storing incoming messages/inputs for combat (e.g. for combos).
		std::vector<Message::MessageID> m_messageBuffer;
		
		/// @brief The maximum duration (in seconds) to hold messages in the buffer.
		/// PURPOSE: Sets a 200ms window to buffer player inputs (e.g. 0.2f). 
		/// INTENT: Human reaction times make frame-perfect inputs frustrating. 
		/// Buffering inputs allows actions to chain smoothly without dropping inputs, 
		/// maintaining the fluid feel of the combat.
		static constexpr float MAX_BUFFER_TIME = 0.2f;

		/// @brief Timer tracking how long the current messages have been buffered.
		float m_bufferTime = 0.0f;

		// Cached component pointers
		CombatBlackBoard* m_blackboard = nullptr;
		HealthComponent* m_health = nullptr;
		FactionComponent* m_tracking = nullptr;

		// Edge-triggered sync caches to avoid per-frame child lookups & broadcast spam
		bool m_hasSyncedSlotFilter = false;
		std::string m_lastSyncedSlotFilter = "";
		size_t m_lastSyncedChildCount = 0;
		bool m_hasNotifiedWeaponState = false;
		bool m_lastNotifiedWeaponActive = false;
		bool m_simulationEnabled = true;

		/**
		 * @brief Path to the standalone combat configuration asset JSON (e.g. "Resources/Data/Combat/Knight_Combat.json").
		 * 
		 * ARCHITECTURAL DECISION:
		 * Decouples combat state machine definitions (combos, windows, hit timings) into external, dedicated JSON assets.
		 * - Isolates combat tuning from world placement: Scene files (GameScene.json) stay lightweight and clean.
		 * - Prevents runtime state corruption: Saving a scene mid-fight never overwrites or pollutes the combat asset.
		 * - Reusability: Multiple enemies/archetypes can reference the exact same combat asset file.
		 */
		std::string m_configPath = "";

	/// @brief visual node 
	bool m_showNodeEditor = false;
	bool m_showStateDetailsEditor = false;
	std::string m_lastTransitionFrom = "";
	std::string m_lastTransitionTo = "";
	float m_transitionPulseTimer = 0.0f;
	GenericNodeGraphView m_nodeGraphView;

#if HEIN_WITH_EDITOR
	struct CachedFSMNodeEntry
	{
		std::string stateName;
		size_t graphNodeIndex = 0;
	};
	struct CachedFSMLinkEntry
	{
		std::string fromState;
		std::string targetState;
		size_t graphLinkIndex = 0;
	};
	GenericGraphDesc m_cachedGraphDesc;
	std::unordered_map<int, std::string> m_cachedNodeIdToName;
	std::vector<CachedFSMNodeEntry> m_cachedGraphNodes;
	std::vector<CachedFSMLinkEntry> m_cachedGraphLinks;
	bool m_nodeGraphDirty = true;

	void RebuildNodeGraphTopology();
	void UpdateNodeGraphRuntimeState();
#endif
	void InvalidateNodeGraph()
	{
#if HEIN_WITH_EDITOR
		m_nodeGraphDirty = true;
#endif
	}

	void RenderNodeGraph();
	void RenderStateDetailsWindow();
	std::string m_selectedNodeName = "";


	public:
	CombatStateMachineComponent(Actor* owner);
		virtual ~CombatStateMachineComponent() override;
	
		void Start() override;

		void Update(float deltaTime) override;
		void LateUpdate(float deltaTime) override;


		std::string GetComponentName() const override { return "CombatStateMachineComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;
		/**
		 * @brief Requests a transition to a new combat state.
		 * @param stateName The string identifier for the target state.
		 */
		bool ChangeState(const std::string& stateName, float blendDuration = 0.2f);

		bool HasState(const std::string& stateName) const
		{
			return m_states.find(stateName) != m_states.end();
		}

		/**
		 * @brief Applies the queued m_pendingState, calling OnExit for the old 
		 *        state and OnEnter for the new state.
		 */
		void ApplyPendingState();
		
		/**
		 * @brief Registers a new state with the state machine.
		 * @param stateName The name used to look up this state.
		 * @param state Unique pointer to the instantiated state object.
		 */
		void AddState(const std::string& stateName, std::unique_ptr<ICombatState> state, const StateConfig& config);
		void AddState(const StateConfig& config);

		/**
		 * @brief Handles incoming messages and potentially adds them to the input buffer.
		 * @param messageID The ID of the received message.
		 */
		void OnMessageAccepted(Message::MessageID messageID) override;
		TickPhase GetTickPhase() const noexcept override { return TickPhase::StateAndLoadout; }

		/**
		 * @brief Processes buffered messages to check if they trigger state changes or combos.
		 * @param deltaTime The time elapsed since the last frame.
		 */
		void ProcessBuffer(float deltaTime);

		/// @brief Checks if the actor is currently in an attacking state.
		bool IsAttacking() const;

		/// @brief Checks if the actor is currently in a blocking state.
		bool IsBlocking() const;

		bool IsWeaponHitboxActive() const;
		int GetCurrentHitstopFrames() const;
		bool IsGuardCounter() const;
		bool IsInDeathState() const;
		bool HasFinishedDeathAnimation() const;
		const StateConfig* GetCurrentStateConfig() const
		{
			auto it = m_stateConfigs.find(m_currentStateName);
			return (it != m_stateConfigs.end()) ? &it->second : nullptr;
		}

		const StateConfig* GetStateConfig(const std::string& name) const
		{
			auto it = m_stateConfigs.find(name);
			return (it != m_stateConfigs.end()) ? &it->second : nullptr;
		}

		const StateConfig* FindDeathConfig() const
		{
			for (const auto& [name, cfg] : m_stateConfigs)
			{
				if (cfg.IsDeathState()) return &cfg;
			}
			return GetStateConfig("Death");
		}
		
		const std::string& GetCurrentStateName() const { return m_currentStateName; }
		const std::unordered_map<std::string, StateConfig>& GetConfigs() const { return m_stateConfigs; }
		bool IsSimulationEnabled() const { return m_simulationEnabled; }
		void SetSimulationEnabled(bool enabled) { m_simulationEnabled = enabled; }

		// --- Modular Asset Configuration ---
		const std::string& GetConfigPath() const { return m_configPath; }
		void SetConfigPath(const std::string& path) { m_configPath = path; }

		/**
		 * @brief Loads states, combos, and transitions from a standalone combat JSON asset.
		 * @param path Relative path to the combat asset file.
		 * @return True if loaded successfully, false on I/O or parsing error.
		 */
		bool LoadFromConfigFile(const std::string& path);

		/**
		 * @brief Persists the current state configurations out to a standalone combat JSON asset.
		 * @param path Target file path. If empty, uses m_configPath.
		 * @return True if written successfully, false on error.
		 */
		bool SaveToConfigFile(const std::string& path = "") const;

	private:
		/**
		 * @brief Internal helper to parse states array and defaultState from a JSON object.
		 */
		void DeserializeStatesFromJSON(const nlohmann::json& data);

		void SyncWeaponSlotFilters(const std::string& activeSlot);

		void RebuildAllStates();


	};
}

