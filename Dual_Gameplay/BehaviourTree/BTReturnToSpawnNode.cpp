#include "pch.h"
#include "BTReturnToSpawnNode.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/TransformComponent.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"

namespace HEIN
{
BTReturnToSpawnNode::BTReturnToSpawnNode(float walkSpeed)
	: m_walkSpeed(walkSpeed)
{
}

void BTReturnToSpawnNode::OnEnter(HEIN::Actor* self, HEIN::ActorManager* /*manager*/, HEIN::ActorID /*targetID*/)
{
	m_isActive = true;
	m_currentState = BTNodeState::Running;
	if (self)
	{
		auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
		if (blackboard)
		{
			blackboard->activeNodeName = GetNodeName();
			blackboard->isAttacking = false;
		}
		if (auto* faction = self->GetComponent<HEIN::FactionComponent>())
		{
			faction->SetLockedOn(false);
		}
		Messenger::Dispatch(self->GetID(), GameplayMessage::COMBAT_EXIT_STRAFE);
	}
}

void BTReturnToSpawnNode::OnExit(HEIN::Actor* self, HEIN::ActorManager* /*manager*/, HEIN::ActorID /*targetID*/)
{
	if (self)
	{
		auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
		if (blackboard)
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		}
	}
	m_isActive = false;
}

void BTReturnToSpawnNode::Abort(HEIN::Actor* self, HEIN::ActorManager* manager, HEIN::ActorID targetID)
{
	OnExit(self, manager, targetID);
	m_isActive = false;
	m_currentState = BTNodeState::Failure;
}

void BTReturnToSpawnNode::Reset()
{
	m_isActive = false;
	m_currentState = BTNodeState::Failure;
}

BTNodeState BTReturnToSpawnNode::Tick(HEIN::Actor* self, HEIN::ActorManager* manager, HEIN::ActorID targetID, float /*deltaTime*/)
{
	if (!self) return BTNodeState::Failure;

	auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
	auto* bt = self->GetComponent<HEIN::BehaviourTreeComponent>();
	auto* transform = self->GetComponent<HEIN::TransformComponent>();
	auto* faction = self->GetComponent<HEIN::FactionComponent>();

	if (!blackboard || !bt || !transform) return BTNodeState::Failure;

	if (!m_isActive || m_currentState != BTNodeState::Running)
	{
		OnEnter(self, manager, targetID);
	}

	DirectX::SimpleMath::Vector3 currentPos = transform->GetPosition();
	DirectX::SimpleMath::Vector3 dirToHome = bt->m_spawnPosition - currentPos;
	dirToHome.y = 0.0f;
	float distanceToHome = dirToHome.Length();

	if (distanceToHome < 2.0f)
	{
		blackboard->activeNodeName = "Idle at Spawn";
		blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		if (faction) faction->SetLockedOn(false);
		blackboard->isLeashing = false;

		OnExit(self, manager, targetID);
		m_currentState = BTNodeState::Success;
		return BTNodeState::Success;
	}

	blackboard->activeNodeName = "Returning to Spawn";
	if (faction) faction->SetLockedOn(false);
	blackboard->isAttacking = false;

	dirToHome.Normalize();
	blackboard->moveIntent = dirToHome;
	blackboard->currentSpeed = m_walkSpeed;

	m_currentState = BTNodeState::Running;
	return BTNodeState::Running;
}
} // namespace HEIN
