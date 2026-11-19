#pragma once
#include "CombatBlackBoard.h"

namespace HEIN
{
	/**
	 * @brief PlayerBlackBoard extends CombatBlackBoard with Player-exclusive combat data
	 * (Shield Block Stamina, Guard Boost, Spontaneous Deflect, Partial Parry, Guard Counter).
	 *
	 * Keeps AI/Boss-specific fields (Behaviour Tree node names, tether leash, 6-permutation
	 * boss combo tables) out of the Player's memory footprint and Inspector UI.
	 */
	struct PlayerBlackBoard : public CombatBlackBoard
	{
		PlayerBlackBoard(Actor* owner)
			: CombatBlackBoard(owner)
		{
			useStamina = true;
			hasGuardCapability = true;
		}

		void InitPlayerDefaults()
		{
		}

		std::string GetComponentName() const override { return "PlayerBlackBoard"; }
	};
}
