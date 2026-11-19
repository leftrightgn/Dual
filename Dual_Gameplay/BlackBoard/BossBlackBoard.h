#pragma once
#include "CombatBlackBoard.h"

namespace HEIN
{
	/**
	 * @brief BossBlackBoard extends CombatBlackBoard with Boss/AI-exclusive data
	 * (Behaviour Tree debug node, spawn/tether leash, target stance perception,
	 * and the 6-permutation 3-hit combo pattern generator: 123, 132, 213, 231, 312, 321).
	 */
	struct BossBlackBoard : public CombatBlackBoard
	{
		BossBlackBoard(Actor* owner)
			: CombatBlackBoard(owner)
		{
			hasMultiParryStagger = true;
		}

		std::string GetComponentName() const override { return "BossBlackBoard"; }
	};
}
