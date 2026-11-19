#pragma once

#include "../../External/Engine/Entities/Actor.h"
#include <functional>

struct GameContext;

namespace HEIN
{
	class ActorManager;

	/**
	 * @class PossessionSystem
	 * @brief Owns ghost/vessel possession swapping, lethal hitstop/death sequencing,
	 * ghost reactivation, and dormant vessel save sanitization.
	 */
	class PossessionSystem
	{
	public:
		void Reset();
		void ClearTransitionState();
		void RefreshPossessPromptActor(ActorManager& actorManager, bool hidePrompt);

		/**
		 * @brief Evaluates nearby unoccupied vessels, updates PossessPrompt UI, and executes [Q] possession swaps.
		 * @return Newly possessed vessel Actor* if a swap occurred this frame, otherwise nullptr.
		 */
		Actor* UpdatePossessionInput(
			GameContext& gameContext,
			ActorManager& actorManager,
			Actor* player,
			bool isPlaying,
			const std::function<void(Actor*)>& onVesselPossessed = nullptr
		);

		/**
		 * @brief Advances lethal hitstop freeze, death animation, corpse cleanup, and ghost reactivation.
		 * @return true while waiting on freeze or death animation frames (caller should defer cleanup).
		 */
		bool UpdatePlayerDeathTransition(
			ActorManager& actorManager,
			Actor* playerDiedActor,
			Actor* enemyActor,
			float deltaTime,
			const std::function<void(Actor*)>& onGhostActivated = nullptr
		);

		/**
		 * @brief Restores possessed vessels back to dormant template state prior to scene JSON serialization.
		 */
		static void SanitizeVesselsForSave(ActorManager& actorManager);

		bool IsGhost() const { return m_isGhost; }
		bool IsDying() const { return m_isDying; }
		ActorID GetTargetVesselID() const { return m_targetVesselID; }
		ActorID GetPossessPromptID() const { return m_possessPromptID; }

		float GetDeathAnimDuration() const { return m_deathAnimDuration; }
		void SetDeathAnimDuration(float duration) { m_deathAnimDuration = duration; }

	private:
		bool m_isGhost = false;
		bool m_isDying = false;
		float m_deathFreezeTimer = 0.0f;
		int m_deathFreezeFrames = 15;
		bool m_isDeathAnimPlaying = false;
		float m_deathAnimTimer = 0.0f;
		float m_deathAnimDuration = 3.90f;
		ActorID m_targetVesselID = INVALID_ACTOR_ID;
		ActorID m_possessPromptID = INVALID_ACTOR_ID;
	};
}
