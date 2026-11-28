#include "pch.h"
#include "BTCheckDistance.h"
#include "BlackBoard/CombatBlackBoard.h"

namespace HEIN
{
HEIN::BTCheckDistance::BTCheckDistance(
	float minDistance, 
	float maxDistance
)
	: m_minDistance(minDistance)
	, m_maxDistance(maxDistance)
{
}

HEIN::BTNodeState HEIN::BTCheckDistance::Tick(HEIN::Actor* self, HEIN::ActorManager* /*manager*/, HEIN::ActorID /*targetID*/, float /*deltaTime*/)
{
	const HEIN::FactionComponent* faction = self ? self->GetComponent<HEIN::FactionComponent>() : nullptr;
	if (faction == nullptr) return BTNodeState::Failure;

	const float dist = faction->GetDistanceToTarget();
	if (dist >= m_minDistance && dist <= m_maxDistance)
	{
		return BTNodeState::Success;
	}

	return BTNodeState::Failure;
}
} // namespace HEIN
