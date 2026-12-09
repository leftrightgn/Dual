#include "pch.h"
#include <functional>
#include "BehaviourTreeComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "CombatStateMachineComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif

namespace HEIN
{
HEIN::BehaviourTreeComponent::BehaviourTreeComponent(Actor* owner)
	: IComponent(owner)
	, m_actorManager(nullptr)
	, m_targetID(INVALID_ACTOR_ID)
{
}

void HEIN::BehaviourTreeComponent::Initialize(
	std::unique_ptr<BTNode> root,
	HEIN::ActorManager* manager, 
	HEIN::ActorID targetID
)
{
	m_rootNode = std::move(root);
	m_actorManager = manager;
	m_targetID = targetID;
	InvalidateNodeGraph();
}

void HEIN::BehaviourTreeComponent::EnsureInitialized()
{
	if (!m_rootNode && m_owner && s_defaultInitializer)
	{
		s_defaultInitializer(m_owner, m_actorManager, m_targetID);
	}
}

void HEIN::BehaviourTreeComponent::Start()
{
	if (!m_hasSetSpawnPosition && m_owner)
	{
		if (auto* tr = m_owner->GetComponent<TransformComponent>())
		{
			m_spawnPosition = tr->GetPosition();
			m_hasSetSpawnPosition = true;
		}
	}
}

void HEIN::BehaviourTreeComponent::Update(float deltaTime)
{
	HEIN::Actor* owner = GetOwner();
	if (!owner) return;

	if (!m_actorManager)
	{
		m_actorManager = owner->GetActorManager();
	}
	if (!m_rootNode)
	{
		EnsureInitialized();
	}

	auto* blackboard = owner->GetComponent<HEIN::CombatBlackBoard>();

	// Handle Paused / Cutscene State
	if (m_isPaused)
	{
		if (m_rootNode && (m_rootNode->IsActive() || m_rootNode->IsRunning()))
		{
			m_rootNode->Abort(owner, m_actorManager, m_targetID);
		}

		if (blackboard)
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->lookIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->isAttacking = false;
			blackboard->activeNodeName = "Cinematic (Paused)";
		}
		if (auto* pausedFaction = owner->GetComponent<HEIN::FactionComponent>())
		{
			pausedFaction->SetLockedOn(false);
		}
		return;
	}

	// Sync with FactionComponent spatial sensor so AI auto-acquires valid hostiles without snapping mid-attack
	auto* tracking = owner->GetComponent<HEIN::FactionComponent>();
	if (tracking)
	{
		tracking->SetAutoAcquire(true);
		HEIN::Actor* curTarget = (m_actorManager && m_targetID != INVALID_ACTOR_ID) ? m_actorManager->GetActor(m_targetID) : nullptr;
		if (!tracking->IsTargetValid(curTarget))
		{
			const HEIN::ActorID bestID = tracking->FindBestTarget();
			m_targetID = bestID;
			tracking->SetTargetID(bestID);
			tracking->SetLockedOn(bestID != INVALID_ACTOR_ID);
		}
		else if (tracking->GetTargetID() != INVALID_ACTOR_ID && tracking->GetTargetID() != m_targetID)
		{
			if (!blackboard || !blackboard->isAttacking)
			{
				m_targetID = tracking->GetTargetID();
			}
			else
			{
				tracking->SetTargetID(m_targetID);
			}
		}
		else if (tracking->GetTargetID() != m_targetID)
		{
			tracking->SetTargetID(m_targetID);
			tracking->SetLockedOn(true);
		}
	}

	// Handle Target Validation
	HEIN::Actor* target = (m_actorManager && m_targetID != INVALID_ACTOR_ID) ? m_actorManager->GetActor(m_targetID) : nullptr;
	const auto* ownerFaction = owner->GetComponent<HEIN::FactionComponent>();
	const auto* targetFaction = target ? target->GetComponent<HEIN::FactionComponent>() : nullptr;
	const auto* targetHealth = target ? target->GetComponent<HEIN::HealthComponent>() : nullptr;
	const bool isTargetDead = (targetHealth && targetHealth->isDead());
	const bool isNotHostile = (ownerFaction && targetFaction && !ownerFaction->IsHostileTo(targetFaction));
	const bool isTargetUntargetable = (targetFaction && !targetFaction->IsTargetable()) || isTargetDead || isNotHostile;
	bool isTargetInvalid = (target == nullptr || m_targetID == INVALID_ACTOR_ID || !target->IsActive() || isTargetUntargetable);

	if (isTargetInvalid)
	{
		if (tracking)
		{
			tracking->SetLockedOn(false);
		}
		auto* sm = owner->GetComponent<HEIN::CombatStateMachineComponent>();
		const auto* curCfg = sm ? sm->GetCurrentStateConfig() : nullptr;
		const bool isFinishingAttack = (blackboard && blackboard->isAttacking) || (curCfg && curCfg->isAttack);
		if (isFinishingAttack)
		{
			// Let the in-progress attack swing finish its follow-through animation instead of snapping mid-hit to Idle
			if (blackboard)
			{
				blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
				blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
				blackboard->lookIntent = DirectX::SimpleMath::Vector3::Zero;
			}
			return;
		}
		if (m_rootNode && (m_rootNode->IsActive() || m_rootNode->IsRunning()))
		{
			m_rootNode->Abort(owner, m_actorManager, m_targetID);
		}

		if (blackboard)
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->lookIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->isAttacking = false;
			blackboard->activeNodeName = isTargetUntargetable
				? "Idle (Ignoring Untargetable)"
				: "Idle (Target Lost)";
		}
		if (sm)
		{
			if (sm->GetCurrentStateName() != "Idle")
			{
				sm->ChangeState("Idle", 0.2f);
			}
		}
		return;
	}

	// Handle Owner Incapacitation / Hit Stun / Poise Break
	if (blackboard)
	{
		const auto* ownerHealth = owner->GetComponent<HEIN::HealthComponent>();
		const bool isOwnerDead = (ownerHealth && ownerHealth->isDead());
		const bool isOwnerIncapacitated = (blackboard->currentStance == CombatStance::Staggered || isOwnerDead);
		if (isOwnerIncapacitated)
		{
			if (m_rootNode && (m_rootNode->IsActive() || m_rootNode->IsRunning()))
			{
				m_rootNode->Abort(GetOwner(), m_actorManager, m_targetID);
			}

			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->lookIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->isAttacking = false;
			blackboard->activeNodeName = isOwnerDead
				? "Incapacitated (Dead)"
				: "Incapacitated (Staggered)";
			return;
		}
	}

	// Execute Active Tree
	if (m_rootNode && m_actorManager)
	{
		if (tracking)
		{
			tracking->RefreshTargetDirectionAndDistance();
		}

		if (blackboard)
		{
			if (auto* targetBB = target->GetComponent<HEIN::CombatBlackBoard>())
			{
				blackboard->targetStance = targetBB->currentStance;
				blackboard->isTargetAttacking = (targetBB->currentStance == CombatStance::OneHand ||
					targetBB->currentStance == CombatStance::AttackWindup ||
					targetBB->currentStance == CombatStance::AttackRelese ||
					targetBB->currentStance == CombatStance::AttackRecovery);
			}
			if (const auto* targetHealthComp = target->GetComponent<HEIN::HealthComponent>())
			{
				blackboard->targetHealth = targetHealthComp->GetCurrentHealth();
			}

			blackboard->elapsedCombatTime += deltaTime;
			if (blackboard->actionCooldownTimer > 0.0f)
			{
				blackboard->actionCooldownTimer -= deltaTime;
			}
		}

		m_rootNode->Tick(owner, m_actorManager, m_targetID, deltaTime);
	}
}

void HEIN::BehaviourTreeComponent::LateUpdate(float /*deltaTime*/)
{
#if HEIN_WITH_EDITOR
	if (m_showNodeEditor)
	{
		RenderNodeGraph();
	}
#endif
}

#if HEIN_WITH_EDITOR
void HEIN::BehaviourTreeComponent::OnInspectorGUI(GameContext& /*gamecontext*/)
{
	if (ImGui::CollapsingHeader("BehaviourTree Component", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::Checkbox("Pause Behaviour Tree", &m_isPaused);
		const char* profileNames[] = { "FullCombat", "TelegraphedSparring", "ThreatLaneSentry", "BeginnerDummy" };
		int profileIdx = static_cast<int>(m_aiProfile);
		if (ImGui::Combo("AI Profile", &profileIdx, profileNames, IM_ARRAYSIZE(profileNames)))
		{
			m_aiProfile = static_cast<EnemyAIProfile>(profileIdx);
			m_rootNode.reset();
			EnsureInitialized();
		}
		ImGui::Checkbox("Open Visual Behaviour Tree View", &m_showNodeEditor);
		ImGui::Separator();
		HEIN::CombatBlackBoard* blackboard = m_owner ? m_owner->GetComponent<HEIN::CombatBlackBoard>() : nullptr;
		const HEIN::FactionComponent* faction = m_owner ? m_owner->GetComponent<HEIN::FactionComponent>() : nullptr;
		const HEIN::HealthComponent* health = m_owner ? m_owner->GetComponent<HEIN::HealthComponent>() : nullptr;
		if (blackboard)
		{
			ImGui::Text("Active Node: %s", blackboard->activeNodeName.c_str());
			if (faction)
			{
				ImGui::Text("Distance To Target: %.2f", faction->GetDistanceToTarget());
				ImGui::Text("Is Locked On: %s", faction->IsLockedOn() ? "Yes" : "No");
			}
			if (health)
			{
				ImGui::Text("Current Health: %.2f / %.2f", health->GetCurrentHealth(), health->GetMaxHealth());
			}
			ImGui::Text("Stamina: %.2f / %.2f", blackboard->currentStamina, blackboard->maxStamina);
			ImGui::Separator();
		}

		ImGui::Text("Spawn/Tether Point");
		ImGui::DragFloat3("Spawn Position", &m_spawnPosition.x, 0.1f);
		ImGui::DragFloat("Aggro/Tether Range", &m_aggroRange, 0.5f, 0.0f, 300.0f);
		if (ImGui::Button("Set Spawn To Current Position"))
		{
			if (m_owner)
			{
				if (auto* transform = m_owner->GetComponent<TransformComponent>())
				{
					m_spawnPosition = transform->GetPosition();
					m_hasSetSpawnPosition = true;
				}
			}
		}
	}
}
#else
void HEIN::BehaviourTreeComponent::OnInspectorGUI(GameContext& /*gamecontext*/) {}
#endif

#if HEIN_WITH_EDITOR
void HEIN::BehaviourTreeComponent::RebuildNodeGraphTopology()
{
	m_cachedGraphDesc.nodes.clear();
	m_cachedGraphDesc.links.clear();
	m_cachedNodeEntries.clear();
	m_cachedGraphDesc.graphTitle = "Behaviour Tree - Visual Node View";
	m_cachedRootPtr = m_rootNode.get();

	if (!m_rootNode) return;

	int nextNodeId = 1;
	int nextPinId = 1000;
	int nextLinkId = 5000;

	std::function<int(const BTNode*, int)> traverseNode = [&](const BTNode* node, int parentOutputPinId) -> int
	{
		if (!node) return 0;

		const int currentId = nextNodeId++;
		GenericGraphNode gNode;
		gNode.id = currentId;
		gNode.title = node->GetNodeName();
		gNode.subtitle = node->GetNodeDetails();

		// Input pin (connects to parent)
		const int inputPinId = nextPinId++;
		gNode.inputPins.push_back({ inputPinId, "In", true });

		int incomingLinkIndex = -1;
		if (parentOutputPinId > 0)
		{
			GenericGraphLink link;
			link.id = nextLinkId++;
			link.startPinId = parentOutputPinId;
			link.endPinId = inputPinId;
			link.isPulsing = false;
			link.pulseTimer = 0.5f;
			incomingLinkIndex = static_cast<int>(m_cachedGraphDesc.links.size());
			m_cachedGraphDesc.links.push_back(std::move(link));
		}

		// Child output pins
		const size_t childCount = node->GetChildCount();
		gNode.outputPins.reserve(childCount);
		for (size_t i = 0; i < childCount; ++i)
		{
			const int outputPinId = nextPinId++;
			char pinLabel[32];
			sprintf_s(pinLabel, "[%zu]", i + 1);
			gNode.outputPins.push_back({ outputPinId, pinLabel, false });

			const BTNode* child = node->GetChild(i);
			traverseNode(child, outputPinId);
		}

		const size_t graphNodeIndex = m_cachedGraphDesc.nodes.size();
		m_cachedGraphDesc.nodes.push_back(std::move(gNode));
		m_cachedNodeEntries.push_back({ node, graphNodeIndex, incomingLinkIndex });
		return currentId;
	};

	traverseNode(m_rootNode.get(), 0);
}

void HEIN::BehaviourTreeComponent::UpdateNodeGraphRuntimeState()
{
	HEIN::CombatBlackBoard* blackboard = m_owner ? m_owner->GetComponent<HEIN::CombatBlackBoard>() : nullptr;
	if (blackboard)
	{
		m_cachedGraphDesc.activeNodeName = blackboard->activeNodeName;
	}
	else
	{
		m_cachedGraphDesc.activeNodeName.clear();
	}

	const std::string& activeName = m_cachedGraphDesc.activeNodeName;
	for (const CachedBTNodeEntry& entry : m_cachedNodeEntries)
	{
		GenericGraphNode& gNode = m_cachedGraphDesc.nodes[entry.graphNodeIndex];
		const bool isRunning = (entry.node->GetState() == BTNodeState::Running) ||
			(!activeName.empty() && activeName.find(gNode.title) != std::string::npos);
		gNode.isActive = isRunning;

		if (entry.incomingLinkIndex >= 0)
		{
			m_cachedGraphDesc.links[static_cast<size_t>(entry.incomingLinkIndex)].isPulsing = isRunning;
		}
	}
}

void HEIN::BehaviourTreeComponent::RenderNodeGraph()
{
	EnsureInitialized();
	if (!m_rootNode)
	{
		ImGui::SetNextWindowSize(ImVec2(850, 600), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("Behaviour Tree - Visual Node View", &m_showNodeEditor))
		{
			ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "No Behaviour Tree initialized on this actor.");
			if (ImGui::Button("Initialize Default AI Tree"))
			{
				EnsureInitialized();
			}
		}
		ImGui::End();
		return;
	}

	if (m_nodeGraphDirty || m_cachedRootPtr != m_rootNode.get())
	{
		RebuildNodeGraphTopology();
		m_nodeGraphDirty = false;
	}

	UpdateNodeGraphRuntimeState();

	int selectedNodeId = 0;
	m_nodeGraphView.Render(m_cachedGraphDesc, &m_showNodeEditor, &selectedNodeId);
}
#else
void HEIN::BehaviourTreeComponent::RenderNodeGraph() {}
#endif

nlohmann::json HEIN::BehaviourTreeComponent::Serialize()
{
	nlohmann::json data;
	data["spawnPosition"] = nlohmann::json::array({ m_spawnPosition.x, m_spawnPosition.y, m_spawnPosition.z });
	data["aggroRange"] = m_aggroRange;
	data["hasSetSpawnPosition"] = m_hasSetSpawnPosition;
	data["aiProfile"] = static_cast<int>(m_aiProfile);
	return data;
}

void HEIN::BehaviourTreeComponent::Deserialize(const nlohmann::json& data)
{
	if (data.contains("spawnPosition") && data["spawnPosition"].is_array() && data["spawnPosition"].size() == 3)
	{
		m_spawnPosition = DirectX::SimpleMath::Vector3(data["spawnPosition"][0], data["spawnPosition"][1], data["spawnPosition"][2]);
	}
	if (data.contains("aggroRange"))
	{
		m_aggroRange = data["aggroRange"];
	}
	if (data.contains("hasSetSpawnPosition"))
	{
		m_hasSetSpawnPosition = data["hasSetSpawnPosition"];
	}
	if (data.contains("aiProfile"))
	{
		const int raw = data["aiProfile"].get<int>();
		m_aiProfile = (raw >= 0 && raw <= 3) ? static_cast<EnemyAIProfile>(raw) : EnemyAIProfile::FullCombat;
	}
}
} // namespace HEIN
