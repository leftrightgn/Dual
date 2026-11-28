#include "pch.h"
#include "BTCheckHealth.h"
#include "Components/HealthComponent.h"
#include "BlackBoard/CombatBlackBoard.h"

namespace HEIN
{
	HEIN::BTCheckHealth::BTCheckHealth(float minPct, float maxPct)
		: m_minPct(minPct)
		, m_maxPct(maxPct)
	{
	}

	HEIN::BTNodeState HEIN::BTCheckHealth::Tick(
		HEIN::Actor* self, 
		HEIN::ActorManager* /*manager*/, 
		HEIN::ActorID /*targetID*/, 
		float /*deltaTime*/
	)
	{
		if (!self) return BTNodeState::Failure;

		const auto* health = self->GetComponent<HEIN::HealthComponent>();
		if (!health) return BTNodeState::Failure;

		const float current = static_cast<float>(health->GetCurrentHealth());
		const float maxH = static_cast<float>(health->GetMaxHealth());

		if (maxH <= 0.0f) return BTNodeState::Failure;

		float pct = current / maxH;

		if (pct >= (m_minPct - 0.001f) && pct <= (m_maxPct + 0.001f))
		{
			return BTNodeState::Success;
		}

		return BTNodeState::Failure;
	}
} // namespace HEIN
