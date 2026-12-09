#include "pch.h"
#include "CharacterMovementComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Animation/DirectionalLocomotionPoseSource.h"
#include "../../External/Engine/Animation/MotionMatchingPoseSource.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cmath>

namespace HEIN
{
static void RotateTowardDirection(
	TransformComponent* transform,
	const DirectX::SimpleMath::Vector3& direction,
	float turnSpeed,
	float deltaTime)
{
	if (!transform || direction.LengthSquared() <= 0.001f) return;

	float targetYaw = atan2f(direction.x, direction.z) + DirectX::XM_PI;
	DirectX::SimpleMath::Vector3 currentRot = transform->GetRotationEuler();

	float difference = targetYaw - currentRot.y;
	while (difference < -DirectX::XM_PI) difference += DirectX::XM_2PI;
	while (difference > DirectX::XM_PI) difference -= DirectX::XM_2PI;

	currentRot.y += difference * (1.0f - std::exp(-turnSpeed * deltaTime));
	currentRot.x = 0.0f;
	currentRot.z = 0.0f;
	transform->SetRotationEuler(currentRot);
}
HEIN::CharacterMovementComponent::CharacterMovementComponent(Actor* owner)
	: IComponent(owner)
	, m_blackboard()
	, m_transform()
	, m_friction(DEFAULT_FRICTION)
	, m_impulseVelocity(DirectX::SimpleMath::Vector3::Zero)
{
}

void HEIN::CharacterMovementComponent::Start()
{
	m_blackboard = m_owner ? m_owner->GetComponent<HEIN::CombatBlackBoard>() : nullptr;
	m_transform = m_owner ? m_owner->GetComponent<HEIN::TransformComponent>() : nullptr;
	m_rigidBody = m_owner ? m_owner->GetComponent<HEIN::RigidBodyComponent>() : nullptr;
	m_sprintTagBit = TagRegistry::Instance().GetOrRegisterBit("Sprint");
	m_strafeTagBit = TagRegistry::Instance().GetOrRegisterBit("Strafe");
	if (m_owner)
	{
		m_skinnedModels = m_owner->GetComponents<HEIN::SkinnedModelComponent>();
		m_animator = m_owner->GetComponent<HEIN::AnimatorComponent>();
		// Auto-attach AnimatorComponent during Start (safe index loop) so existing scenes gain generic intent driving.
		if (!m_animator && !m_skinnedModels.empty())
		{
			m_animator = m_owner->AddComponent<HEIN::AnimatorComponent>();
		}
		if (m_animator && m_autoCrossfadeLocomotion)
		{
			m_animator->SetLocomotionDriven(true);
		}
	}
}

void HEIN::CharacterMovementComponent::SetAutoCrossfadeLocomotion(bool enable)
{
	m_autoCrossfadeLocomotion = enable;
	if (!m_animator && m_owner)
	{
		m_animator = m_owner->GetComponent<HEIN::AnimatorComponent>();
	}
	if (m_animator)
	{
		m_animator->SetLocomotionDriven(enable);
	}
}

void HEIN::CharacterMovementComponent::ApplyImpulse(const DirectX::SimpleMath::Vector3& impulse)
{
	float mass = 1.0f;
	if (m_rigidBody != nullptr)
	{
		mass = m_rigidBody->GetMass();
		if (std::isnan(mass) || mass <= 0.001f) mass = 1.0f;
	}
	else if (m_owner != nullptr)
	{
		m_rigidBody = m_owner->GetComponent<HEIN::RigidBodyComponent>();
		if (m_rigidBody != nullptr)
		{
			mass = m_rigidBody->GetMass();
			if (std::isnan(mass) || mass <= 0.001f) mass = 1.0f;
		}
	}

	// Delta v = Impulse * (1.0f / mass)
	DirectX::SimpleMath::Vector3 massWeightedDeltaV = impulse * (1.0f / mass);
	m_impulseVelocity += massWeightedDeltaV;
}

void HEIN::CharacterMovementComponent::ApplyLaunchVelocity(const DirectX::SimpleMath::Vector3& velocityDelta)
{
	m_impulseVelocity += velocityDelta;
}

void HEIN::CharacterMovementComponent::ApplyEffectiveVelocityToPhysics(
	float deltaTime,
	const DirectX::SimpleMath::Vector3& effectiveVelocity)
{
	if (m_rigidBody != nullptr && !m_rigidBody->isKinematic())
	{
		if (std::abs(m_impulseVelocity.y) > 0.01f)
		{
			if (m_impulseVelocity.y > 0.01f)
			{
				// Immediately clear grounded state on upward jump launch so floor clamping never cancels takeoff.
				m_rigidBody->SetGrounded(false);
				if (m_blackboard) m_blackboard->isGrounded = false;
			}
			m_rigidBody->SetVelocity(DirectX::SimpleMath::Vector3(effectiveVelocity.x, m_impulseVelocity.y, effectiveVelocity.z));
			m_impulseVelocity.y = 0.0f;
		}
		else
		{
			m_rigidBody->SetHorizontalVelocity(effectiveVelocity);
		}
	}
	else if (m_transform != nullptr)
	{
		m_transform->SetPosition(m_transform->GetPosition() + effectiveVelocity * deltaTime);
	}
}

void HEIN::CharacterMovementComponent::Update(float deltaTime)
{
	if (!m_movementEnabled) return;

	if (m_owner)
	{
		if (!m_blackboard) m_blackboard = m_owner->GetComponent<HEIN::CombatBlackBoard>();
		if (!m_transform) m_transform = m_owner->GetComponent<HEIN::TransformComponent>();
	}
	if (!m_transform || !m_blackboard) return;

	// During Hitstop (Hit Freeze), preserve stored knockback m_impulseVelocity without friction decay
	// so the full kinetic knockback releases on the exact frame hitstop ends.
	if (m_owner != nullptr && m_owner->IsHitstopped())
	{
		return;
	}

	// Lazy refresh of cached components if invalidated or added post-Start
	if (!m_rigidBody && m_owner)
	{
		m_rigidBody = m_owner->GetComponent<HEIN::RigidBodyComponent>();
	}
	if (m_skinnedModels.empty() && m_owner)
	{
		m_skinnedModels = m_owner->GetComponents<HEIN::SkinnedModelComponent>();
	}
	if (m_rigidBody != nullptr)
	{
		m_blackboard->isGrounded = m_rigidBody->IsGrounded();
		// Clear mid-air jump budget and fall debounce once solidly back on the ground.
		if (m_blackboard->isGrounded && !m_blackboard->isJumping)
		{
			m_blackboard->airJumpsUsed = 0;
			m_blackboard->ungroundedTimer = 0.0f;
		}
	}
	// Zero voluntary ground locomotion when stamina is completely spent (knockback impulses still resolve cleanly).
	const bool isStaminaMoveLocked = m_blackboard->IsMovementStaminaLocked();
	if (isStaminaMoveLocked && !m_blackboard->isAttacking && !m_blackboard->isJumping &&
		m_blackboard->currentStance != HEIN::CombatStance::Dodging)
	{
		m_blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		m_blackboard->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		m_blackboard->isSprinting = false;
	}

	// Derive blackboard speed directly from configurable Walk/Run gait speeds for actors without a combat state machine.
	if (m_useGaitSpeeds)
	{
		const bool hasMove = (m_blackboard->moveIntent.LengthSquared() > 0.01f);
		const bool sprintActive = hasMove && m_blackboard->isSprinting && m_blackboard->CanSprint();
		m_blackboard->currentSpeed = hasMove ? (sprintActive ? m_runSpeed : m_walkSpeed) : 0.0f;
	}

	// Pull root-motion state from AnimatorComponent (when an attached SkinnedModelComponent is visible) into CombatBlackBoard.
	if (!m_animator && m_owner)
	{
		m_animator = m_owner->GetComponent<HEIN::AnimatorComponent>();
	}
	m_blackboard->hasRootMotion = false;
	m_blackboard->rootMotionVelocity = DirectX::SimpleMath::Vector3::Zero;
	m_blackboard->rootMotionDelta = DirectX::SimpleMath::Vector3::Zero;
	bool hasVisibleSkinnedModel = false;
	for (auto* model : m_skinnedModels)
	{
		if (model != nullptr && model->IsVisible())
		{
			hasVisibleSkinnedModel = true;
			break;
		}
	}
	const bool activeModelHasRootMotionEnabled = hasVisibleSkinnedModel && (m_animator != nullptr) && m_animator->IsRootMotionEnabled();
	if (hasVisibleSkinnedModel && m_animator != nullptr && m_animator->HasActiveRootMotion())
	{
		m_blackboard->hasRootMotion = true;
		m_blackboard->rootMotionVelocity = m_animator->GetRootMotionVelocity();
		m_blackboard->rootMotionDelta = m_animator->GetRootMotionDelta();
	}

	// Only suppress synthetic velocity fallbacks for actors whose pose database supplies real root-motion locomotion.
	const bool strictRootMotionLocomotion = m_useLocomotionRootMotion &&
		activeModelHasRootMotionEnabled &&
		m_animator != nullptr &&
		m_animator->IsLocomotionDriven() &&
		m_animator->HasRootMotionLocomotion();

	// Decay horizontal external impulses (knockback, blast) via ground friction without damping vertical jump launch velocity
	const float horizImpulseSq = m_impulseVelocity.x * m_impulseVelocity.x + m_impulseVelocity.z * m_impulseVelocity.z;
	if (horizImpulseSq > 0.0001f)
	{
		const float frictionAlpha = 1.0f - std::exp(-m_friction * deltaTime);
		m_impulseVelocity.x *= (1.0f - frictionAlpha);
		m_impulseVelocity.z *= (1.0f - frictionAlpha);
		if ((m_impulseVelocity.x * m_impulseVelocity.x + m_impulseVelocity.z * m_impulseVelocity.z) <= 0.0001f)
		{
			m_impulseVelocity.x = 0.0f;
			m_impulseVelocity.z = 0.0f;
		}
	}

	bool allowRootMotion = m_blackboard->hasRootMotion;

	bool isActionRootMotion = (
		m_blackboard->isAttacking ||
		m_blackboard->isJumping ||
		m_blackboard->currentStance == HEIN::CombatStance::AttackRelese ||
		m_blackboard->currentStance == HEIN::CombatStance::OneHand ||
		m_blackboard->currentStance == HEIN::CombatStance::AttackWindup ||
		m_blackboard->currentStance == HEIN::CombatStance::AttackRecovery ||
		m_blackboard->currentStance == HEIN::CombatStance::Jumping ||
		m_blackboard->currentStance == HEIN::CombatStance::Dodging
	);

	bool isLocomotionMoving = (
		m_useLocomotionRootMotion &&
		m_blackboard->currentSpeed > 0.001f &&
		m_blackboard->moveIntent.LengthSquared() > 0.0001f
	);

	const bool isDodging = (m_blackboard->currentStance == HEIN::CombatStance::Dodging);
	// Clip-driven dodges (e.g. Backflip) stay 100% controlled by bone root motion even during stationary crouch/land phases.
	const bool clipDrivenDodge = isDodging && hasVisibleSkinnedModel && (m_animator != nullptr) && m_animator->IsCurrentClipRootMotionDriven();

	if (isDodging && m_blackboard->keepFacingTargetOnDodge && allowRootMotion && !clipDrivenDodge)
	{
		const float horizRootSq = m_blackboard->rootMotionVelocity.x * m_blackboard->rootMotionVelocity.x
			+ m_blackboard->rootMotionVelocity.z * m_blackboard->rootMotionVelocity.z;
		const float alignDot = m_blackboard->rootMotionVelocity.x * m_blackboard->moveIntent.x
			+ m_blackboard->rootMotionVelocity.z * m_blackboard->moveIntent.z;
		if (horizRootSq <= 0.25f || alignDot < 0.0f)
		{
			allowRootMotion = false;
		}
	}

	if (clipDrivenDodge && activeModelHasRootMotionEnabled)
	{
		allowRootMotion = true;
	}
	else if (!isActionRootMotion && !isLocomotionMoving)
	{
		allowRootMotion = false;
	}

	float timeScale = (m_owner != nullptr) ? m_owner->GetEffectiveTimeScale() : 1.0f;

	// Check if root motion is actively driving movement (e.g. active root-motion model during attacks or jumps)
	if (allowRootMotion)
	{
		DirectX::SimpleMath::Vector3 clipVelocity = m_blackboard->rootMotionVelocity;
		// Only steer synthetic/forward-roll dodges onto desiredDir; clip-driven evades follow exact hip displacement.
		if (isDodging && !m_blackboard->isAttacking && !clipDrivenDodge)
		{
			DirectX::SimpleMath::Vector3 desiredDir(m_blackboard->moveIntent.x, 0.0f, m_blackboard->moveIntent.z);
			if (desiredDir.LengthSquared() > 0.0001f)
			{
				desiredDir.Normalize();
				const float rootHorizSpeed = std::sqrt(clipVelocity.x * clipVelocity.x + clipVelocity.z * clipVelocity.z);
				const float targetHorizSpeed = std::max(rootHorizSpeed, m_blackboard->currentSpeed * timeScale);
				if (targetHorizSpeed > 0.001f)
				{
					clipVelocity.x = desiredDir.x * targetHorizSpeed;
					clipVelocity.z = desiredDir.z * targetHorizSpeed;
				}
			}
		}
		else if (isLocomotionMoving && !isActionRootMotion && timeScale > 0.001f)
		{
			const auto* lockFaction = m_owner ? m_owner->GetComponent<HEIN::FactionComponent>() : nullptr;
			const bool isLockedOnWalk = (lockFaction != nullptr && lockFaction->IsLockedOn()) &&
				m_strafeWhileLockedOn &&
				!(m_faceMoveDirectionOnSprint && m_blackboard->isSprinting && m_blackboard->CanSprint());

			const float rootHorizSpeed = std::sqrt(clipVelocity.x * clipVelocity.x + clipVelocity.z * clipVelocity.z);
			if (isLockedOnWalk)
			{
				// Steer lock-on strafe velocity immediately along player moveIntent so Left/Right walking never stalls behind root-motion crossfades.
				DirectX::SimpleMath::Vector3 desiredDir(m_blackboard->moveIntent.x, 0.0f, m_blackboard->moveIntent.z);
				if (desiredDir.LengthSquared() > 0.0001f)
				{
					desiredDir.Normalize();
					const float responsiveSpeed = std::max(rootHorizSpeed, std::min(m_blackboard->currentSpeed, m_walkSpeed) * timeScale);
					clipVelocity.x = desiredDir.x * responsiveSpeed;
					clipVelocity.z = desiredDir.z * responsiveSpeed;
				}
			}
			else if (rootHorizSpeed < 1.0f)
			{
				// Prevent zero-speed stalls when a locomotion handoff clip reports near-zero horizontal root motion.
				const float fallbackSpeed = std::min(m_blackboard->currentSpeed, m_walkSpeed) * timeScale;
				clipVelocity.x = m_blackboard->moveIntent.x * fallbackSpeed;
				clipVelocity.z = m_blackboard->moveIntent.z * fallbackSpeed;
			}
		}
		m_blackboard->currentVelocity = clipVelocity;
		DirectX::SimpleMath::Vector3 effectiveVelocity = m_blackboard->currentVelocity + m_impulseVelocity;
		ApplyEffectiveVelocityToPhysics(deltaTime, effectiveVelocity);
	}
	else
	{
		// Stagger handling: cancel move intent if configured for this actor
		if (m_cancelMoveOnStagger && m_blackboard->currentStance == HEIN::CombatStance::Staggered)
		{
			m_blackboard->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		}

		// Scale desired velocity by local time-scale; when moving without active root motion (e.g. sprint-to-walk transition), keep walking smoothly instead of stalling at zero.
		const float fallbackMoveSpeed = (strictRootMotionLocomotion && !isActionRootMotion)
			? std::min(m_blackboard->currentSpeed, m_walkSpeed)
			: m_blackboard->currentSpeed;
		DirectX::SimpleMath::Vector3 desiredVelocity = (strictRootMotionLocomotion && !isActionRootMotion && !isLocomotionMoving)
			? DirectX::SimpleMath::Vector3::Zero
			: (m_blackboard->moveIntent * (fallbackMoveSpeed * timeScale));

		if (timeScale <= 0.001f)
		{
			m_blackboard->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		}
		else
		{
			const float activeFriction = (strictRootMotionLocomotion && !isActionRootMotion && m_blackboard->moveIntent.LengthSquared() <= 0.01f)
				? std::max(0.1f, m_stopFriction)
				: m_friction;
			const float frictionAlpha = 1.0f - std::exp(-activeFriction * deltaTime);
			m_blackboard->currentVelocity = DirectX::SimpleMath::Vector3::Lerp(
				m_blackboard->currentVelocity,
				desiredVelocity,
				frictionAlpha
			);
		}

		DirectX::SimpleMath::Vector3 effectiveVelocity = m_blackboard->currentVelocity + m_impulseVelocity;
		ApplyEffectiveVelocityToPhysics(deltaTime, effectiveVelocity);
	}

	// Push genre-agnostic LocomotionIntent into AnimatorComponent every frame with zero string lookups.
	if (m_animator != nullptr)
	{
		LocomotionIntent intent;
		const float intentSpeed = (m_blackboard->currentSpeed > 0.001f)
			? (m_blackboard->currentSpeed * timeScale)
			: ((m_blackboard->moveIntent.LengthSquared() > 0.01f) ? timeScale : 0.0f);
		intent.desiredVelocity = m_blackboard->moveIntent * intentSpeed;
		intent.currentVelocity = m_blackboard->currentVelocity;
		intent.isGrounded = m_blackboard->isGrounded;

		const auto* faction = m_owner ? m_owner->GetComponent<HEIN::FactionComponent>() : nullptr;
		const DirectX::SimpleMath::Vector3 dirToTarget = faction ? faction->GetDirToTarget() : DirectX::SimpleMath::Vector3::Zero;
		const bool factionLockedOn = (faction != nullptr && faction->IsLockedOn());
		const bool hasLockTarget = factionLockedOn && dirToTarget.LengthSquared() > 0.001f;

		// Require Sprint clips only when state speed allows running so slow guarded actions (e.g. Block) keep walking legs.
		float sprintMinSpeed = 0.5f * (m_walkSpeed + m_runSpeed);
		if (const auto* mm = m_animator->GetMotionMatchingPoseSource())
		{
			const MotionMatchingConfig& mmCfg = mm->GetConfig();
			sprintMinSpeed = 0.5f * (mmCfg.defaultWalkSpeed + mmCfg.defaultRunSpeed);
		}
		const bool isBlocking = (m_blackboard->currentStance == HEIN::CombatStance::Blocking);
		const bool stateAllowsSprint = !isBlocking && (intentSpeed >= sprintMinSpeed);
		const bool activeSprint = stateAllowsSprint &&
			m_blackboard->isSprinting &&
			(m_blackboard->moveIntent.LengthSquared() > 0.01f) &&
			m_blackboard->CanSprint();

		// Keep facing synced with character yaw rotation: face locked target during strafe, face movement during sprint.
		const bool lockStrafeActive = hasLockTarget && !(m_faceMoveDirectionOnSprint && activeSprint);
		intent.orientToMovement = !lockStrafeActive;
		if (lockStrafeActive)
		{
			intent.desiredFacing = dirToTarget;
		}
		else if (m_blackboard->moveIntent.LengthSquared() > 0.001f)
		{
			intent.desiredFacing = m_blackboard->moveIntent;
		}
		else
		{
			intent.desiredFacing = m_transform->GetForward();
		}

		if (m_sprintTagBit != TagBitset::INVALID_BIT)
		{
			if (activeSprint)
			{
				intent.requiredTags.SetBit(m_sprintTagBit);
			}
			else
			{
				intent.forbiddenTags.SetBit(m_sprintTagBit);
			}
		}
		if (lockStrafeActive && m_strafeTagBit != TagBitset::INVALID_BIT)
		{
			intent.requiredTags.SetBit(m_strafeTagBit);
		}
		m_animator->SetLocomotionIntent(intent);

		if (m_autoCrossfadeLocomotion)
		{
			m_animator->SetLocomotionDriven(true);
			if (m_syncedWalkAnimName != m_walkAnimName || m_syncedIdleAnimName != m_idleAnimName)
			{
				if (auto* directional = m_animator->GetDirectionalPoseSource())
				{
					DirectionalLocomotionConfig cfg = directional->GetConfig();
					cfg.idleClip = m_idleAnimName;
					cfg.walkFallbackClip = m_walkAnimName;
					directional->SetConfig(cfg);
				}
				m_syncedWalkAnimName = m_walkAnimName;
				m_syncedIdleAnimName = m_idleAnimName;
			}
		}
	}
	else if (m_autoCrossfadeLocomotion && m_animator)
	{
		if (m_blackboard->moveIntent.LengthSquared() > 0.01f)
		{
			if (m_animator->HasAnimation(m_walkAnimName))
			{
				m_animator->CrossfadeAnimation(m_walkAnimName, 0.15f);
			}
		}
		else
		{
			if (m_animator->HasAnimation(m_idleAnimName))
			{
				m_animator->CrossfadeAnimation(m_idleAnimName, 0.15f);
			}
		}
	}
	const auto* health = m_owner ? m_owner->GetComponent<HEIN::HealthComponent>() : nullptr;
	const bool isAlive = (!health || !health->isDead());
	const bool canRotate = isAlive && (m_blackboard->currentStance != HEIN::CombatStance::Staggered);
	if (!canRotate) return;

	const auto* faction = m_owner ? m_owner->GetComponent<HEIN::FactionComponent>() : nullptr;
	const bool isLockedOn = (faction && faction->IsLockedOn()) && m_allowLockOnFacing;
	const float distToTarget = faction ? faction->GetDistanceToTarget() : 0.0f;
	const DirectX::SimpleMath::Vector3 dirToTarget = faction ? faction->GetDirToTarget() : DirectX::SimpleMath::Vector3::Zero;
	const bool suppressLockOnForRoll = isDodging && !m_blackboard->keepFacingTargetOnDodge;
	const bool isBlockingStance = (m_blackboard->currentStance == HEIN::CombatStance::Blocking);
	const bool suppressLockOnForSprint = m_faceMoveDirectionOnSprint && !isBlockingStance && m_blackboard->isSprinting && m_blackboard->CanSprint() && !isDodging && !m_blackboard->isAttacking && (m_blackboard->moveIntent.LengthSquared() > 0.001f);
	// Committed straight-line charges lock their initial heading instead of tracking the target mid-charge.
	const bool suppressLockOnForCharge = m_blackboard->isMovementDirectionLocked;
	const bool faceLockedTarget = isLockedOn && !suppressLockOnForRoll && !suppressLockOnForSprint && !suppressLockOnForCharge && (m_strafeWhileLockedOn || m_blackboard->isAttacking || m_blackboard->moveIntent.LengthSquared() <= 0.001f);
	const bool holdFacingDuringDodge = isDodging && m_blackboard->keepFacingTargetOnDodge;
	const bool beyondMinTurnDist = (distToTarget <= 0.001f) || (distToTarget >= m_minLockOnTurnDistance);
	if (faceLockedTarget && beyondMinTurnDist && dirToTarget.LengthSquared() > 0.001f)
	{
		float turnSpeed = (m_blackboard->currentTurnSpeed > 0.0f) ? m_blackboard->currentTurnSpeed : 10.0f;
		if (isDodging) turnSpeed = std::max(turnSpeed, 24.0f);
		RotateTowardDirection(m_transform, dirToTarget, turnSpeed, deltaTime);
	}
	else if (!holdFacingDuringDodge && m_blackboard->moveIntent.LengthSquared() > 0.001f)
	{
		float turnSpeed = (m_blackboard->currentTurnSpeed > 0.0f) ? m_blackboard->currentTurnSpeed : 10.0f;
		if (isDodging)
		{
			turnSpeed = std::max(turnSpeed, 24.0f);
		}
		// Dampen yaw spin while feet remain in static Idle until real stride root motion takes over.
		else if (strictRootMotionLocomotion && !m_blackboard->isAttacking && !m_blackboard->hasRootMotion)
		{
			turnSpeed *= std::clamp(m_idleTurnRateScale, 0.0f, 1.0f);
		}
		RotateTowardDirection(m_transform, m_blackboard->moveIntent, turnSpeed, deltaTime);
	}
}

#if HEIN_WITH_EDITOR
void HEIN::CharacterMovementComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
	if (ImGui::CollapsingHeader("CharacterMovementComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::DragFloat("Friction", &m_friction, 0.1f, 0.0f, 50.0f);
		char walkBuf[64];
		strcpy_s(walkBuf, m_walkAnimName.c_str());
		if (ImGui::InputText("Walk Anim", walkBuf, sizeof(walkBuf))) m_walkAnimName = walkBuf;
		char idleBuf[64];
		strcpy_s(idleBuf, m_idleAnimName.c_str());
		if (ImGui::InputText("Idle Anim", idleBuf, sizeof(idleBuf))) m_idleAnimName = idleBuf;
		ImGui::Text("Impulse: (%.2f, %.2f, %.2f)", m_impulseVelocity.x, m_impulseVelocity.y, m_impulseVelocity.z);
		if (m_blackboard)
		{
			ImGui::Text("Velocity: (%.2f, %.2f, %.2f)", 
				m_blackboard->currentVelocity.x, m_blackboard->currentVelocity.y, m_blackboard->currentVelocity.z);
			ImGui::DragFloat("Move Speed", &m_blackboard->currentSpeed, 0.5f, 0.0f, 200.0f);
			ImGui::DragFloat("Turn Speed", &m_blackboard->currentTurnSpeed, 0.1f, 0.0f, 50.0f);
		}
		ImGui::Separator();
		ImGui::Text("Locomotion & Physics Behavior:");
		ImGui::Checkbox("Use Locomotion Root Motion", &m_useLocomotionRootMotion);
		ImGui::Checkbox("Cancel Move on Stagger", &m_cancelMoveOnStagger);
		ImGui::Checkbox("Auto Crossfade Locomotion", &m_autoCrossfadeLocomotion);
		ImGui::Checkbox("Allow Lock-On Facing", &m_allowLockOnFacing);
		ImGui::Checkbox("Strafe While Locked On", &m_strafeWhileLockedOn);
		ImGui::Checkbox("Face Move Direction on Sprint", &m_faceMoveDirectionOnSprint);
		ImGui::DragFloat("Min Lock-On Turn Distance", &m_minLockOnTurnDistance, 0.1f, 0.0f, 15.0f);
		ImGui::DragFloat("Stop Friction", &m_stopFriction, 0.5f, 1.0f, 80.0f);
		ImGui::SliderFloat("Idle Turn Rate Scale", &m_idleTurnRateScale, 0.0f, 1.0f);
		ImGui::Checkbox("Use Gait Speeds", &m_useGaitSpeeds);
		if (m_useGaitSpeeds)
		{
			ImGui::DragFloat("Walk Speed", &m_walkSpeed, 0.5f, 1.0f, 150.0f);
			ImGui::DragFloat("Run Speed", &m_runSpeed, 0.5f, 1.0f, 200.0f);
		}
	}
}
#else
void HEIN::CharacterMovementComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif

nlohmann::json HEIN::CharacterMovementComponent::Serialize()
{
	nlohmann::json data = IComponent::Serialize();
	data["Friction"] = m_friction;
	data["StopFriction"] = m_stopFriction;
	data["IdleTurnRateScale"] = m_idleTurnRateScale;
	data["WalkAnimName"] = m_walkAnimName;
	data["IdleAnimName"] = m_idleAnimName;
	data["UseLocomotionRootMotion"] = m_useLocomotionRootMotion;
	data["CancelMoveOnStagger"] = m_cancelMoveOnStagger;
	data["AutoCrossfadeLocomotion"] = m_autoCrossfadeLocomotion;
	data["AllowLockOnFacing"] = m_allowLockOnFacing;
	data["StrafeWhileLockedOn"] = m_strafeWhileLockedOn;
	data["FaceMoveDirectionOnSprint"] = m_faceMoveDirectionOnSprint;
	data["MinLockOnTurnDistance"] = m_minLockOnTurnDistance;
	data["UseGaitSpeeds"] = m_useGaitSpeeds;
	data["WalkSpeed"] = m_walkSpeed;
	data["RunSpeed"] = m_runSpeed;
	return data;
}

void HEIN::CharacterMovementComponent::Deserialize(const nlohmann::json& data)
{
	IComponent::Deserialize(data);
	if (data.contains("Friction")) m_friction = data["Friction"];
	if (data.contains("StopFriction")) m_stopFriction = data["StopFriction"];
	if (data.contains("IdleTurnRateScale")) m_idleTurnRateScale = data["IdleTurnRateScale"];
	if (data.contains("WalkAnimName")) m_walkAnimName = data["WalkAnimName"].get<std::string>();
	if (data.contains("IdleAnimName")) m_idleAnimName = data["IdleAnimName"].get<std::string>();
	if (data.contains("UseLocomotionRootMotion")) m_useLocomotionRootMotion = data["UseLocomotionRootMotion"];
	if (data.contains("CancelMoveOnStagger")) m_cancelMoveOnStagger = data["CancelMoveOnStagger"];
	if (data.contains("AutoCrossfadeLocomotion")) m_autoCrossfadeLocomotion = data["AutoCrossfadeLocomotion"];
	if (data.contains("AllowLockOnFacing")) m_allowLockOnFacing = data["AllowLockOnFacing"];
	if (data.contains("StrafeWhileLockedOn")) m_strafeWhileLockedOn = data["StrafeWhileLockedOn"];
	if (data.contains("FaceMoveDirectionOnSprint")) m_faceMoveDirectionOnSprint = data["FaceMoveDirectionOnSprint"];
	if (data.contains("MinLockOnTurnDistance")) m_minLockOnTurnDistance = data["MinLockOnTurnDistance"];
	if (data.contains("UseGaitSpeeds")) m_useGaitSpeeds = data["UseGaitSpeeds"];
	if (data.contains("WalkSpeed")) m_walkSpeed = data["WalkSpeed"];
	if (data.contains("RunSpeed")) m_runSpeed = data["RunSpeed"];
}
} // namespace HEIN
