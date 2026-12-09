#include "pch.h"
#include "BTAttackNode.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"
#include <cmath>

namespace HEIN
{
HEIN::BTAttackNode::BTAttackNode(
	float attackDuration,
	float minAttackDistance,
	bool isHeavyAttack,
	float postAttackCooldown
)
	: m_attackDuration(attackDuration)
	, m_timer(0.0f)
	, m_minAttackDis(minAttackDistance)
	, m_isAttacking(false)
	, m_isHeavyAttack(isHeavyAttack)
	, m_postAttackCooldown(postAttackCooldown)
{
}

void BTAttackNode::OnEnter(HEIN::Actor* self, HEIN::ActorManager* /*manager*/, HEIN::ActorID /*targetID*/)
{
	m_timer = 0.0f;
	m_isAttacking = false;
	m_inHeavyRecovery = false;
	m_heavyRecoveryTimer = 0.0f;
	m_isActive = true;
	m_currentState = BTNodeState::Running;

	if (!self) return;

	auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
	if (!blackboard) return;

	blackboard->activeNodeName = GetNodeName();

	if (blackboard->UsesMultiParryStagger() && !m_isHeavyAttack)
	{
		blackboard->RollNextBossComboPattern();
		blackboard->activeNodeName = "Combo Attack [" + blackboard->activeComboPatternName + "]";
	}

	if (m_isHeavyAttack)
	{
		Messenger::Dispatch(self->GetID(), GameplayMessage::COMBAT_ACTION_HEAVY_ATTACK);
	}
	else
	{
		Messenger::Dispatch(self->GetID(), GameplayMessage::COMBAT_ACTION_ATTACK);
	}

	m_isAttacking = true;
	blackboard->isAttacking = true;
	if (auto* faction = self->GetComponent<HEIN::FactionComponent>())
	{
		faction->SetLockedOn(true);
	}
}

void BTAttackNode::OnExit(HEIN::Actor* self, HEIN::ActorManager* /*manager*/, HEIN::ActorID /*targetID*/)
{
	if (self)
	{
		auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
		if (blackboard)
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->isAttacking = false;
		}
		if (auto* faction = self->GetComponent<HEIN::FactionComponent>())
		{
			faction->SetLockedOn(false);
		}
		Messenger::Dispatch(self->GetID(), Message::HITBOX_DEACTIVATE);
		Messenger::Dispatch(self->GetID(), Message::HITBOX_RESET);
	}
	m_isAttacking = false;
	m_inHeavyRecovery = false;
	m_heavyRecoveryTimer = 0.0f;
	m_timer = 0.0f;
}

void BTAttackNode::Abort(HEIN::Actor* self, HEIN::ActorManager* manager, HEIN::ActorID targetID)
{
	OnExit(self, manager, targetID);
	m_isActive = false;
	m_currentState = BTNodeState::Failure;
}

void BTAttackNode::Reset()
{
	m_timer = 0.0f;
	m_isAttacking = false;
	m_inHeavyRecovery = false;
	m_heavyRecoveryTimer = 0.0f;
	m_isActive = false;
	m_currentState = BTNodeState::Failure;
}

HEIN::BTNodeState HEIN::BTAttackNode::Tick(HEIN::Actor* self, HEIN::ActorManager* manager, HEIN::ActorID targetID, float deltaTime)
{
	if (!self) return BTNodeState::Failure;

	auto* blackboard = self->GetComponent<HEIN::CombatBlackBoard>();
	if (!blackboard) return BTNodeState::Failure;

	auto* faction = self->GetComponent<HEIN::FactionComponent>();
	const float distToTarget = faction ? faction->GetDistanceToTarget() : 0.0f;
	const DirectX::SimpleMath::Vector3 dirToTarget = faction ? faction->GetDirToTarget() : DirectX::SimpleMath::Vector3::Zero;

	if (!m_isActive || m_currentState != BTNodeState::Running)
	{
		if (distToTarget > m_minAttackDis)
		{
			m_isActive = false;
			m_currentState = BTNodeState::Failure;
			return BTNodeState::Failure;
		}
		OnEnter(self, manager, targetID);
	}

	const auto* health = self->GetComponent<HEIN::HealthComponent>();
	if ((health && health->isDead()) || blackboard->currentStance == HEIN::CombatStance::Staggered)
	{
		OnExit(self, manager, targetID);
		m_isActive = false;
		m_currentState = BTNodeState::Failure;
		return BTNodeState::Failure;
	}

	// Hold the actor firmly planted in place after a heavy stampede/slam so it pauses before moving again.
	if (m_inHeavyRecovery)
	{
		blackboard->activeNodeName = "Heavy Recovery Pause";
		blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		blackboard->currentSpeed = 0.0f;
		blackboard->isAttacking = false;
		if (faction)
		{
			faction->SetLockedOn(false);
		}
		m_heavyRecoveryTimer -= deltaTime;
		if (m_heavyRecoveryTimer <= 0.0f)
		{
			if (m_postAttackCooldown > 0.0f)
			{
				blackboard->actionCooldownTimer = m_postAttackCooldown;
			}
			OnExit(self, manager, targetID);
			m_isActive = false;
			m_currentState = BTNodeState::Success;
			return BTNodeState::Success;
		}
		return BTNodeState::Running;
	}

	bool shouldTrackTarget = m_isHeavyAttack
		? (m_timer < GameConstants::BossAI::HeavyLungeCutoffTime && m_timer < (m_attackDuration * m_heavyTrackRatio))
		: (m_timer < m_comboTrackTime || blackboard->currentStance == HEIN::CombatStance::AttackWindup);

	if (faction)
	{
		faction->SetLockedOn(shouldTrackTarget);
	}

	if (m_isHeavyAttack)
	{
		if (shouldTrackTarget && distToTarget > m_lungeDistanceThreshold)
		{
			blackboard->moveIntent = dirToTarget;
			blackboard->currentSpeed = m_lungeSpeed;
		}
		else
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->currentSpeed = 0.0f;
		}
	}
	else
	{
		if (shouldTrackTarget && distToTarget > m_stepDistanceThreshold)
		{
			blackboard->moveIntent = dirToTarget;
			blackboard->currentSpeed = m_stepSpeed;
		}
		else
		{
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		}
	}

	// Use time-scaled deltaTime so hitstop and anticipation wind-up pauses stay synced with CombatStateMachine
	m_timer += deltaTime;

	const int currentComboIdx = blackboard->UsesMultiParryStagger() ? blackboard->comboIndex : 0;
	bool isComplete = false;
	if (!m_isHeavyAttack && m_timer >= GameConstants::BossAI::EarlySwingMissTimeout && currentComboIdx == 0 && !blackboard->lastAttackHit)
	{
		isComplete = true;
	}

	if (m_timer > GameConstants::BossAI::AttackStateMinCheckTime && !blackboard->isAttacking &&
		blackboard->currentStance != HEIN::CombatStance::AttackRelese &&
		blackboard->currentStance != HEIN::CombatStance::AttackWindup)
	{
		isComplete = true;
	}

	// Wait for the active attack state (including the last stage of a combo) to finish its clip before exiting
	const bool stateStillAttacking = blackboard->isAttacking ||
		blackboard->currentStance == HEIN::CombatStance::AttackWindup ||
		blackboard->currentStance == HEIN::CombatStance::AttackRelese;
	if (m_timer >= m_attackDuration && (!stateStillAttacking || m_timer >= (m_attackDuration * 1.6f)))
	{
		isComplete = true;
	}

	if (isComplete)
	{
		// After a heavy stampede finishes its slam, pause briefly in place before handing control back to Strafe/Chase.
		if (m_isHeavyAttack && m_postHeavyPauseDuration > 0.0f)
		{
			m_inHeavyRecovery = true;
			m_heavyRecoveryTimer = m_postHeavyPauseDuration;
			blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
			blackboard->currentSpeed = 0.0f;
			blackboard->isAttacking = false;
			if (faction)
			{
				faction->SetLockedOn(false);
			}
			Messenger::Dispatch(self->GetID(), GameplayMessage::COMBAT_STOP_MOVEMENT);
			Messenger::Dispatch(self->GetID(), Message::HITBOX_DEACTIVATE);
			Messenger::Dispatch(self->GetID(), Message::HITBOX_RESET);
			return BTNodeState::Running;
		}
		if (m_postAttackCooldown > 0.0f)
		{
			blackboard->actionCooldownTimer = m_postAttackCooldown;
		}
		OnExit(self, manager, targetID);
		m_isActive = false;
		m_currentState = BTNodeState::Success;
		return BTNodeState::Success;
	}

	m_currentState = BTNodeState::Running;
	return BTNodeState::Running;
}
} // namespace HEIN
