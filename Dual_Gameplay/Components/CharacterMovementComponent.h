#pragma once
#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
#include <cstdint>
#include <string>
#include <vector>

namespace HEIN
{
	struct CombatBlackBoard;
	class AnimatorComponent;
	class TransformComponent;
	class RigidBodyComponent;
	class SkinnedModelComponent;
	class Actor;

	/**
	 * @class CharacterMovementComponent
	 * @brief Handles logic related to moving a character actor within the game world.
	 * 
	 * Reads input or behavior decisions (via blackboard or inputs) and updates 
	 * the actor's TransformComponent appropriately while factoring in physics 
	 * like friction.
	 */
	// Handles character physics movement, rotation, and applying forces 
	// based on the actor's CombatBlackBoard state (moveIntent, currentStance, etc.).
	class CharacterMovementComponent : public HEIN::IComponent
	{
	private:
		/// @brief Default friction applied to stop the character when no input is given.
		static constexpr float DEFAULT_FRICTION = 20.0f;
		static constexpr float DEFAULT_STOP_FRICTION = 24.0f;

	private:
		/// @brief Pointer to the combat blackboard, used to retrieve movement targets/states.
		HEIN::CombatBlackBoard* m_blackboard;

		/// @brief Pointer to the owner's transform, used to apply movement translation.
		HEIN::TransformComponent* m_transform;

		/// @brief Cached pointer to the owner's rigid body to eliminate per-frame GetComponent lookups.
		HEIN::RigidBodyComponent* m_rigidBody = nullptr;

		/// @brief Cached skinned model components on this actor to eliminate per-frame heap allocations.
		std::vector<HEIN::SkinnedModelComponent*> m_skinnedModels;

		/// @brief Cached generic animator driver component for zero-coupling locomotion intent output.
		HEIN::AnimatorComponent* m_animator = nullptr;
		uint8_t m_sprintTagBit = 0xFF;
		uint8_t m_strafeTagBit = 0xFF;
		std::string m_syncedWalkAnimName;
		std::string m_syncedIdleAnimName;

		/// @brief Current friction value applied to this character's movement.
		float m_friction;
		float m_stopFriction = DEFAULT_STOP_FRICTION;
		float m_idleTurnRateScale = 0.25f;

		/// @brief External physical impulse velocity (hit knockback, blast, etc.) decaying via friction.
		DirectX::SimpleMath::Vector3 m_impulseVelocity;
		std::string m_walkAnimName = "Walk";
		std::string m_idleAnimName = "Idle";

		// Locomotion & Physics Behavior Configuration (Golden Rule compliant)
		bool m_useLocomotionRootMotion = true;
		bool m_cancelMoveOnStagger = true;
		bool m_autoCrossfadeLocomotion = false;
		bool m_allowLockOnFacing = true;
		bool m_strafeWhileLockedOn = true;
		bool m_faceMoveDirectionOnSprint = true;
		float m_minLockOnTurnDistance = 2.5f;
		bool m_useGaitSpeeds = false;
		float m_walkSpeed = 20.0f;
		float m_runSpeed = 50.0f;
		bool m_movementEnabled = true;

	private:
		void ApplyEffectiveVelocityToPhysics(float deltaTime, const DirectX::SimpleMath::Vector3& effectiveVelocity);

	public:
		CharacterMovementComponent(Actor* owner);
	
		void Start() override;
	
		void Update(float deltaTime) override;
		TickPhase GetTickPhase() const noexcept override { return TickPhase::Locomotion; }

		/// @brief Applies an instantaneous physical impulse vector (e.g. hit knockback) to the character,
		/// scaling velocity delta by inverse mass from RigidBodyComponent in adherence to Newton's second law.
		void ApplyImpulse(const DirectX::SimpleMath::Vector3& impulse);

		/// @brief Applies a mass-invariant self-launch velocity delta (e.g. jump or dash velocity) directly to motion.
		void ApplyLaunchVelocity(const DirectX::SimpleMath::Vector3& velocityDelta);

		DirectX::SimpleMath::Vector3 GetImpulseVelocity() const { return m_impulseVelocity; }
		void ClearImpulse() { m_impulseVelocity = DirectX::SimpleMath::Vector3::Zero; }
		bool IsMovementEnabled() const { return m_movementEnabled; }
		void SetMovementEnabled(bool enabled) { m_movementEnabled = enabled; }

		const std::string& GetWalkAnimName() const { return m_walkAnimName; }
		void SetWalkAnimName(const std::string& name) { m_walkAnimName = name; }
		const std::string& GetIdleAnimName() const { return m_idleAnimName; }
		void SetIdleAnimName(const std::string& name) { m_idleAnimName = name; }

		bool GetUseLocomotionRootMotion() const { return m_useLocomotionRootMotion; }
		void SetUseLocomotionRootMotion(bool enable) { m_useLocomotionRootMotion = enable; }

		bool GetCancelMoveOnStagger() const { return m_cancelMoveOnStagger; }
		void SetCancelMoveOnStagger(bool enable) { m_cancelMoveOnStagger = enable; }

		bool GetAutoCrossfadeLocomotion() const { return m_autoCrossfadeLocomotion; }
		void SetAutoCrossfadeLocomotion(bool enable);

		bool GetAllowLockOnFacing() const { return m_allowLockOnFacing; }
		void SetAllowLockOnFacing(bool enable) { m_allowLockOnFacing = enable; }

		bool GetStrafeWhileLockedOn() const { return m_strafeWhileLockedOn; }
		void SetStrafeWhileLockedOn(bool enable) { m_strafeWhileLockedOn = enable; }

		bool GetFaceMoveDirectionOnSprint() const { return m_faceMoveDirectionOnSprint; }
		void SetFaceMoveDirectionOnSprint(bool enable) { m_faceMoveDirectionOnSprint = enable; }

		float GetMinLockOnTurnDistance() const { return m_minLockOnTurnDistance; }
		void SetMinLockOnTurnDistance(float dist) { m_minLockOnTurnDistance = dist; }

		float GetStopFriction() const { return m_stopFriction; }
		void SetStopFriction(float friction) { m_stopFriction = friction; }

		float GetIdleTurnRateScale() const { return m_idleTurnRateScale; }
		void SetIdleTurnRateScale(float scale) { m_idleTurnRateScale = scale; }

		bool GetUseGaitSpeeds() const { return m_useGaitSpeeds; }
		void SetUseGaitSpeeds(bool enable) { m_useGaitSpeeds = enable; }

		float GetWalkSpeed() const { return m_walkSpeed; }
		void SetWalkSpeed(float speed) { m_walkSpeed = speed; }

		float GetRunSpeed() const { return m_runSpeed; }
		void SetRunSpeed(float speed) { m_runSpeed = speed; }

		void OnInspectorGUI(GameContext& gameContext) override;

		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;

		std::string GetComponentName() const override { return "CharacterMovementComponent"; }
	};
}