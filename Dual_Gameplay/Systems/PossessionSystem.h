#pragma once

#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "SimpleMath.h"
#include <cfloat>
#include <functional>

struct GameContext;

namespace HEIN
{
	class ActorManager;

	enum class SlingshotPhase
	{
		None,
		Aiming,
		InFlight,
		Intercepted
	};

	struct SlingshotVisualState
	{
		SlingshotPhase phase = SlingshotPhase::None;
		DirectX::SimpleMath::Vector3 startPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 endPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 soulPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 flightDir = DirectX::SimpleMath::Vector3::UnitZ;
		DirectX::SimpleMath::Vector3 threatPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 interceptPos = DirectX::SimpleMath::Vector3::Zero;
		bool hasThreat = false;
		bool isLineThreatened = false;
		float aimTensionRatio = 0.0f;
		float worldTimeScale = 1.0f;
		ActorID sourceVesselID = INVALID_ACTOR_ID;
		ActorID targetVesselID = INVALID_ACTOR_ID;
		ActorID soulActorID = INVALID_ACTOR_ID;
	};

	struct PossessionCallbacks
	{
		std::function<void(Actor* newVessel, bool preserveLockOn, ActorID lockedTargetID, bool wasNearMiss)> onVesselPossessed;
		std::function<void(Actor* ghostActor)> onGhostActivated;
		std::function<void()> onSoulGameOver;
		std::function<void(SlingshotPhase newPhase)> onSlingshotPhaseChanged;
	};

	/**
	 * @class PossessionSystem
	 * @brief Owns vessel registration, Hold-Q slow-mo Soul Slingshot aiming and bullet-cam flight,
	 * hostile line-of-intercept Game Over detection, lingering vacated vessels, and fast live vessel death.
	 */
	class PossessionSystem
	{
	public:
		void Reset();
		void ClearTransitionState();
		void RefreshPossessPromptActor(ActorManager& actorManager, bool hidePrompt);

		// Registers a vessel as attuned so the player can slingshot into it from anywhere.
		void RegisterVessel(Actor* vessel);

		/**
		 * @brief Advances Hold-Q slow-mo aiming, bullet-cam Soul flight, intercept checks,
		 * lingering vacated vessels, parry cooldown resets, and walk-up attunement.
		 * @return Newly possessed vessel Actor* if a swap/attunement completed this frame, otherwise nullptr.
		 */
		Actor* UpdatePossessionInput(
			GameContext& gameContext,
			ActorManager& actorManager,
			Actor* player,
			bool isPlaying,
			float rawDt,
			float worldDt,
			ActorID lockedTargetID,
			const PossessionCallbacks& callbacks
		);

		/**
		 * @brief Advances fast vessel shatter transition and live 1-HP Ghost ejection (or Game Over if no vessels remain).
		 * @return true while waiting on freeze or shatter frames (caller should defer cleanup).
		 */
		bool UpdatePlayerDeathTransition(
			ActorManager& actorManager,
			Actor* playerDiedActor,
			Actor* enemyActor,
			float deltaTime,
			const std::function<void(Actor*)>& onGhostActivated = nullptr,
			const std::function<void()>& onNoVesselsLeftGameOver = nullptr
		);

		/**
		 * @brief Restores possessed vessels back to dormant template state prior to scene JSON serialization.
		 */
		static void SanitizeVesselsForSave(ActorManager& actorManager);
		static void PublishAbilityHudState(const UISlotBindingState& state) { MutablePublishedHudState() = state; }
		static const UISlotBindingState& GetPublishedAbilityHudState() { return MutablePublishedHudState(); }

		bool IsGhost() const { return m_isGhost; }
		void SetGhostState(bool isGhost) { m_isGhost = isGhost; }
		bool IsDying() const { return m_isDying; }
		bool IsSlingshotActive() const { return m_phase != SlingshotPhase::None; }
		SlingshotPhase GetSlingshotPhase() const { return m_phase; }
		float GetWorldTimeScale() const { return m_worldTimeScale; }
		float GetSwapCooldownRemaining() const { return m_swapCooldownTimer; }
		float GetBaseSwapCooldown() const { return m_activeSwapCooldownMax; }
		bool HasRegisteredTargetVessel(ActorManager& actorManager, Actor* currentActor) const;
		const SlingshotVisualState& GetVisualState() const { return m_visualState; }

		ActorID GetTargetVesselID() const { return m_targetVesselID; }
		ActorID GetPossessPromptID() const { return m_possessPromptID; }

		float GetDeathAnimDuration() const { return m_deathAnimDuration; }
		void SetDeathAnimDuration(float duration) { m_deathAnimDuration = duration; }

	private:
		static UISlotBindingState& MutablePublishedHudState()
		{
			static UISlotBindingState s_state;
			return s_state;
		}
		void SetPhase(SlingshotPhase nextPhase, const PossessionCallbacks& callbacks);
		void UpdateTimeScale(float rawDt);
		void UpdateLingeringVessel(ActorManager& actorManager, float worldDt, Actor* activePlayer);
		Actor* FindNearbyUnregisteredOrDormantVessel(ActorManager& actorManager, Actor* player, bool unregisteredOnly) const;
		Actor* PickRegisteredTargetVessel(GameContext& gameContext, ActorManager& actorManager, Actor* player) const;
		bool HasAnyOtherAvailableVessel(ActorManager& actorManager, Actor* excludeActor) const;
		Actor* FindReusableGhostActor(ActorManager& actorManager, Actor* excludeActor) const;
		void EvaluateLineThreat(
			ActorManager& actorManager,
			const DirectX::SimpleMath::Vector3& startPos,
			const DirectX::SimpleMath::Vector3& endPos,
			uint32_t playerFactionMask
		);
		void LaunchSlingshotFlight(
			GameContext& gameContext,
			ActorManager& actorManager,
			Actor* sourceActor,
			Actor* targetVessel,
			ActorID lockedTargetID,
			const PossessionCallbacks& callbacks
		);
		void TriggerSoulIntercept(
			GameContext& gameContext,
			ActorManager& actorManager,
			const DirectX::SimpleMath::Vector3& impactPos,
			const PossessionCallbacks& callbacks
		);
		Actor* RecoverFromNonLethalIntercept(
			GameContext& gameContext,
			ActorManager& actorManager,
			const DirectX::SimpleMath::Vector3& impactPos,
			const PossessionCallbacks& callbacks
		);
		void CompleteSlingshotLanding(
			GameContext& gameContext,
			ActorManager& actorManager,
			const PossessionCallbacks& callbacks
		);
		void OrientActorTowardTarget(Actor* actor, Actor* target) const;
		void ApplySwapSurgeBuff(Actor* vessel, bool wasNearMiss) const;

	private:
		bool m_isGhost = false;
		bool m_isDying = false;
		float m_deathFreezeTimer = 0.0f;
		int m_deathFreezeFrames = 8;
		bool m_isDeathAnimPlaying = false;
		float m_deathAnimTimer = 0.0f;
		float m_deathAnimDuration = 0.60f;
		ActorID m_targetVesselID = INVALID_ACTOR_ID;
		ActorID m_possessPromptID = INVALID_ACTOR_ID;

		// Slingshot state & dual-clock time dilation
		SlingshotPhase m_phase = SlingshotPhase::None;
		float m_worldTimeScale = 1.0f;
		float m_aimTimeScale = 0.25f;
		float m_flightTimeScale = 0.25f;
		float m_interceptTimeScale = 0.08f;
		float m_aimElapsed = 0.0f;
		float m_maxAimDuration = 1.75f;
		float m_swapCooldownTimer = 0.0f;
		float m_baseSwapCooldown = 1.50f;
		float m_activeSwapCooldownMax = 1.50f;
		float m_cancelAimCooldown = 0.55f;

		// Active flight tracking
		ActorID m_sourceVesselID = INVALID_ACTOR_ID;
		ActorID m_flightTargetVesselID = INVALID_ACTOR_ID;
		ActorID m_flightSoulActorID = INVALID_ACTOR_ID;
		ActorID m_savedLockOnTargetID = INVALID_ACTOR_ID;
		bool m_wasLockedOnBeforeSwap = false;
		DirectX::SimpleMath::Vector3 m_flightStartPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 m_flightEndPos = DirectX::SimpleMath::Vector3::Zero;
		float m_flightElapsed = 0.0f;
		float m_flightDuration = 0.45f;
		float m_flightArcHeight = 6.0f;
		float m_minHostileDistInFlight = FLT_MAX;
		float m_interceptDangerRadius = 32.0f;
		float m_interceptHitRadius = 15.0f;
		float m_nearMissRadius = 46.0f;
		float m_interceptHoldTimer = 0.0f;
		float m_interceptHoldDuration = 0.72f;
		bool m_gameOverDispatched = false;

		// Old vessel lingering action & brief aggro bait
		ActorID m_lingeringVesselID = INVALID_ACTOR_ID;
		float m_lingeringTimer = 0.0f;
		float m_lingeringMaxDuration = 0.65f;
		bool m_launchedWithLingeringBait = false;

		SlingshotVisualState m_visualState;
	};
}
