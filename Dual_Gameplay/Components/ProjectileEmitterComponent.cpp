#include "pch.h"
#include "Components/ProjectileEmitterComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "BlackBoard/PlayerBlackBoard.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/EncounterTriggerComponent.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/DebugingTools/DebugCollisionRenderer.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Message/Messenger.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cmath>

namespace HEIN
{
namespace
{
	float DistanceSqPointToSegment(
		const DirectX::SimpleMath::Vector3& pt,
		const DirectX::SimpleMath::Vector3& segA,
		const DirectX::SimpleMath::Vector3& segB,
		DirectX::SimpleMath::Vector3& outClosest)
	{
		DirectX::SimpleMath::Vector3 ab = segB - segA;
		float lenSq = ab.LengthSquared();
		float t = (lenSq > 1e-6f) ? std::clamp((pt - segA).Dot(ab) / lenSq, 0.0f, 1.0f) : 0.0f;
		outClosest = segA + ab * t;
		return DirectX::SimpleMath::Vector3::DistanceSquared(pt, outClosest);
	}
}

ProjectileEmitterComponent::ProjectileEmitterComponent(Actor* owner, ActorManager* actorManager)
	: IComponent(owner)
	, m_actorManager(actorManager)
{
}

ActorManager* ProjectileEmitterComponent::ResolveActorManager()
{
	if (!m_actorManager && m_owner)
	{
		m_actorManager = m_owner->GetActorManager();
	}
	return m_actorManager;
}

void ProjectileEmitterComponent::Start()
{
	ResolveActorManager();
}

void ProjectileEmitterComponent::Clear()
{
	for (auto& proj : m_projectiles)
	{
		proj.active = false;
	}
	m_nextCursor = 0;
}

bool ProjectileEmitterComponent::HasActiveProjectiles() const
{
	for (const auto& proj : m_projectiles)
	{
		if (proj.active)
		{
			return true;
		}
	}
	return false;
}

void ProjectileEmitterComponent::EmitProjectile(const ProjectileParams& params)
{
	ResolveActorManager();

	ActiveProjectile& slot = m_projectiles[m_nextCursor];
	m_nextCursor = (m_nextCursor + 1) % MAX_PROJECTILES;

	DirectX::SimpleMath::Vector3 dir = params.direction;
	if (dir.LengthSquared() < 1e-5f)
	{
		dir = DirectX::SimpleMath::Vector3::UnitZ;
		if (m_owner)
		{
			if (auto* tr = m_owner->GetComponent<TransformComponent>())
			{
				dir = tr->GetForward();
			}
		}
	}
	if (dir.LengthSquared() > 1e-5f)
	{
		dir.Normalize();
	}

	float speed = (params.speed > 1.0f) ? params.speed : m_defaultSpeed;

	slot.position = params.origin;
	slot.prevPosition = params.origin;
	slot.velocity = dir * speed;
	slot.gravityScale = params.gravityScale;
	slot.homingTurnRate = params.homingTurnRate;
	slot.radius = (params.radius > 0.1f) ? params.radius : m_defaultRadius;
	slot.damage = params.damage;
	slot.knockbackForce = params.knockbackForce;
	slot.lifetime = 0.0f;
	slot.maxLifetime = (params.maxLifetime > 0.05f) ? params.maxLifetime : 3.0f;
	if (m_owner)
	{
		if (const auto* bb = m_owner->GetComponent<CombatBlackBoard>())
		{
			if (bb->maxAttackRange > 1.0f && speed > 1.0f)
			{
				slot.maxLifetime = std::min(slot.maxLifetime, bb->maxAttackRange / speed);
			}
		}
	}
	slot.explosionRadius = params.explosionRadius;
	slot.trailEmitAccumulator = 0.0f;
	slot.color = params.color;
	slot.impactParticleEffect = params.impactParticleEffect;
	slot.impactSoundCue = params.impactSoundCue;
	slot.targetActorID = params.targetActor ? params.targetActor->GetID() : INVALID_ACTOR_ID;
	slot.active = true;
}
void ProjectileEmitterComponent::EmitProjectileBurst(const ProjectileParams& baseParams, int count, float spreadAngleDeg)
{
	if (count <= 1)
	{
		EmitProjectile(baseParams);
		return;
	}

	DirectX::SimpleMath::Vector3 baseDir = baseParams.direction;
	if (baseDir.LengthSquared() < 1e-5f)
	{
		baseDir = DirectX::SimpleMath::Vector3::UnitZ;
	}
	else
	{
		baseDir.Normalize();
	}

	const float totalSpreadRad = DirectX::XMConvertToRadians(spreadAngleDeg);
	const float startAngle = -0.5f * totalSpreadRad;
	const float stepAngle = totalSpreadRad / static_cast<float>(count - 1);

	for (int i = 0; i < count; ++i)
	{
		float yawOffset = startAngle + stepAngle * static_cast<float>(i);
		DirectX::SimpleMath::Matrix rotMat = DirectX::SimpleMath::Matrix::CreateRotationY(yawOffset);
		ProjectileParams p = baseParams;
		p.direction = DirectX::SimpleMath::Vector3::TransformNormal(baseDir, rotMat);
		EmitProjectile(p);
	}
}

bool ProjectileEmitterComponent::IsTargetHostile(Actor* candidate) const
{
	if (!candidate || !m_owner || !candidate->IsActive()) return false;
	if (candidate->GetID() == m_owner->GetID()) return false;

	auto* health = candidate->GetComponent<HealthComponent>();
	if (!health || health->isDead() || health->IsInvincible()) return false;
	if (const auto* enc = candidate->GetComponent<EncounterTriggerComponent>())
	{
		if (enc->IsEncounterDormant()) return false;
	}

	ActorType myType = m_owner->GetActorType();
	ActorType targetType = candidate->GetActorType();

	if (myType == ActorType::Player)
	{
		return targetType == ActorType::Enemy;
	}
	if (myType == ActorType::Enemy)
	{
		return targetType == ActorType::Player;
	}
	return (targetType == ActorType::Player || targetType == ActorType::Enemy);
}

Actor* ProjectileEmitterComponent::FindBestHomingTarget(
	const DirectX::SimpleMath::Vector3& pos,
	const DirectX::SimpleMath::Vector3& dir) const
{
	if (!m_actorManager) return nullptr;

	DirectX::SimpleMath::Vector3 normDir = dir;
	if (normDir.LengthSquared() < 1e-5f) return nullptr;
	normDir.Normalize();

	Actor* bestTarget = nullptr;
	float bestScore = FLT_MAX;
	float maxHomingRange = m_defaultSpeed;
	if (m_owner)
	{
		if (const auto* ownerBB = m_owner->GetComponent<CombatBlackBoard>())
		{
			if (ownerBB->maxAttackRange > 1.0f)
			{
				maxHomingRange = ownerBB->maxAttackRange;
			}
		}
	}
	constexpr float kMinCosHalfCone = 0.42f; // ~65 deg cone

	for (auto* bb : m_actorManager->GetActiveComponents<CombatBlackBoard>())
	{
		if (!bb) continue;
		Actor* candidate = bb->GetOwner();
		if (!IsTargetHostile(candidate)) continue;

		auto* tr = candidate->GetComponent<TransformComponent>();
		if (!tr) continue;

		DirectX::SimpleMath::Vector3 targetCenter = tr->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 9.0f, 0.0f);
		DirectX::SimpleMath::Vector3 toCandidate = targetCenter - pos;
		float dist = toCandidate.Length();
		if (dist <= 0.1f || dist > maxHomingRange) continue;

		toCandidate /= dist;
		float dot = normDir.Dot(toCandidate);
		if (dot < kMinCosHalfCone) continue;

		float score = dist * (1.25f - dot);
		if (score < bestScore)
		{
			bestScore = score;
			bestTarget = candidate;
		}
	}

	return bestTarget;
}

bool ProjectileEmitterComponent::CheckProjectileHit(
	ActiveProjectile& proj,
	Actor*& outDirectHitTarget,
	DirectX::SimpleMath::Vector3& outHitPoint)
{
	outDirectHitTarget = nullptr;
	outHitPoint = proj.position;

	if (!m_actorManager) return false;

	const float bodyRadius = 4.5f + proj.radius;
	const float hitRadiusSq = bodyRadius * bodyRadius;

	for (auto* bb : m_actorManager->GetActiveComponents<CombatBlackBoard>())
	{
		if (!bb) continue;
		Actor* candidate = bb->GetOwner();
		if (!IsTargetHostile(candidate)) continue;

		auto* health = candidate->GetComponent<HealthComponent>();
		if (!health || health->IsInvincible()) continue;

		auto* tr = candidate->GetComponent<TransformComponent>();
		if (!tr) continue;

		DirectX::SimpleMath::Vector3 basePos = tr->GetPosition();
		DirectX::SimpleMath::Vector3 chestPos = basePos + DirectX::SimpleMath::Vector3(0.0f, 9.0f, 0.0f);

		DirectX::SimpleMath::Vector3 closestPt;
		float distSq = DistanceSqPointToSegment(chestPos, proj.prevPosition, proj.position, closestPt);
		if (distSq <= hitRadiusSq)
		{
			outDirectHitTarget = candidate;
			outHitPoint = closestPt;
			return true;
		}
	}

	return false;
}

void ProjectileEmitterComponent::ApplyHitToTarget(
	const ActiveProjectile& proj,
	Actor* target,
	const DirectX::SimpleMath::Vector3& impactPoint,
	const DirectX::SimpleMath::Vector3& impactDir,
	float damageScale)
{
	if (!target) return;

	auto* health = target->GetComponent<HealthComponent>();
	if (!health || health->isDead() || health->IsInvincible()) return;

	float finalDamage = proj.damage * damageScale;
	auto* targetSM = target->GetComponent<CombatStateMachineComponent>();
	auto* targetPlayerBB = target->GetComponent<PlayerBlackBoard>();

	bool isBlocked = false;
	bool isParried = false;
	bool skipHitStun = false;
	float knockbackScale = damageScale;

	if (targetSM && targetSM->IsBlocking() && targetPlayerBB &&
		!targetPlayerBB->isBlockBroken && targetPlayerBB->currentBlockStamina > 0.0f)
	{
		isBlocked = true;
		const bool canParry = (targetPlayerBB->blockActiveTimer <= targetPlayerBB->parryActiveWindow &&
							   targetPlayerBB->parryLockoutTimer <= 0.0f);
		if (canParry)
		{
			isParried = true;
			finalDamage = 0.0f;
			knockbackScale = 0.0f;
			targetPlayerBB->currentBlockStamina = std::min(
				targetPlayerBB->maxBlockStamina,
				targetPlayerBB->currentBlockStamina + targetPlayerBB->parryStaminaRestore
			);
			targetPlayerBB->guardCounterWindowTimer = targetPlayerBB->guardCounterWindowDuration;
		}
		else
		{
			float staminaCost = finalDamage * (1.0f - (targetPlayerBB->guardBoost / GameConstants::Combat::GuardPercentDivisor));
			targetPlayerBB->currentBlockStamina -= std::max(5.0f, staminaCost);
			if (targetPlayerBB->currentBlockStamina <= 0.0f)
			{
				targetPlayerBB->currentBlockStamina = 0.0f;
				targetPlayerBB->isBlockBroken = true;
				targetPlayerBB->staminaRegenDelayTimer = targetPlayerBB->guardBreakDelayTimer;
				finalDamage *= targetPlayerBB->guardBreakChipDamageRatio;
				isBlocked = false;
				knockbackScale *= targetPlayerBB->guardBreakPushbackMultiplier;
			}
			else
			{
				finalDamage *= 0.25f;
				skipHitStun = true;
				knockbackScale *= targetPlayerBB->blockPushbackMultiplier;
				targetPlayerBB->staminaRegenDelayTimer = targetPlayerBB->blockRegenDelay;
			}
		}
	}

	if (finalDamage > 0.0f)
	{
		health->ApplyDamage(finalDamage);
	}

	DirectX::SimpleMath::Vector3 flatDir = impactDir;
	flatDir.y = 0.0f;
	if (flatDir.LengthSquared() > 1e-5f)
	{
		flatDir.Normalize();
	}
	else if (auto* targetTr = target->GetComponent<TransformComponent>())
	{
		flatDir = targetTr->GetPosition() - proj.position;
		flatDir.y = 0.0f;
		if (flatDir.LengthSquared() > 1e-5f) flatDir.Normalize();
		else flatDir = DirectX::SimpleMath::Vector3::UnitZ;
	}

	DirectX::SimpleMath::Vector3 impulse = flatDir * (proj.knockbackForce * knockbackScale);
	if (impulse.LengthSquared() > 1e-4f)
	{
		if (auto* moveComp = target->GetComponent<CharacterMovementComponent>())
		{
			moveComp->ApplyImpulse(impulse);
		}
		else if (auto* rb = target->GetComponent<RigidBodyComponent>())
		{
			rb->SetHorizontalVelocity(rb->GetVelocity() + impulse);
		}
	}

	if (!isBlocked && !skipHitStun)
	{
		if (targetSM)
		{
			targetSM->ChangeState("Stun", GameConstants::Combat::StunStateTransitionDuration);
		}
		Messenger::GetInstance()->Notify(target->GetID(), Message::HIT_STUN);
	}

	if (auto* particle = target->GetComponent<ParticleComponent>())
	{
		CombatImpactDesc impact;
		impact.contactPoint = impactPoint;
		impact.contactNormal = -flatDir;
		impact.intensity = (proj.explosionRadius > 0.0f) ? 1.5f : 1.0f;
		impact.impactType = isParried ? CombatImpactType::Parry : (isBlocked ? CombatImpactType::Block : CombatImpactType::Damage);
		particle->OnCombatImpact(impact);
	}
	else if (m_owner)
	{
		if (auto* ownerParticle = m_owner->GetComponent<ParticleComponent>())
		{
			if (!proj.impactParticleEffect.empty())
			{
				ownerParticle->EmitCue(proj.impactParticleEffect, impactPoint, -flatDir, 1.0f);
			}
		}
	}

	SoundComponent* soundComp = target->GetComponent<SoundComponent>();
	if (!soundComp && m_owner)
	{
		soundComp = m_owner->GetComponent<SoundComponent>();
	}
	if (soundComp)
	{
		if (isParried)
		{
			soundComp->PlayCombatImpact(CombatImpactSoundType::ParryClash, 1.1f);
		}
		else if (isBlocked)
		{
			soundComp->PlayCombatImpact(CombatImpactSoundType::BlockGuard, 1.0f);
		}
		else if (!proj.impactSoundCue.empty())
		{
			soundComp->PlayCueOrFallbackPath(proj.impactSoundCue, AudioBus::CombatSFX, 1.0f);
		}
	}

	if (m_owner)
	{
		if (auto* attBB = m_owner->GetComponent<CombatBlackBoard>())
		{
			attBB->lastAttackHit = true;
		}
		Messenger::GetInstance()->Notify(m_owner->GetID(), Message::ATTACK_HIT_CONFIRMED);
	}
}

void ProjectileEmitterComponent::DetonateProjectile(
	ActiveProjectile& proj,
	Actor* directTarget,
	const DirectX::SimpleMath::Vector3& impactPoint)
{
	DirectX::SimpleMath::Vector3 dir = proj.velocity;
	if (dir.LengthSquared() > 1e-5f) dir.Normalize();
	else dir = DirectX::SimpleMath::Vector3::UnitZ;

	if (directTarget != nullptr)
	{
		ApplyHitToTarget(proj, directTarget, impactPoint, dir, 1.0f);
	}

	if (proj.explosionRadius > 0.0f && m_actorManager)
	{
		const float splashSq = proj.explosionRadius * proj.explosionRadius;
		for (auto* bb : m_actorManager->GetActiveComponents<CombatBlackBoard>())
		{
			if (!bb) continue;
			Actor* candidate = bb->GetOwner();
			if (!candidate || candidate == directTarget || !IsTargetHostile(candidate)) continue;

			auto* tr = candidate->GetComponent<TransformComponent>();
			if (!tr) continue;

			DirectX::SimpleMath::Vector3 targetCenter = tr->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 9.0f, 0.0f);
			float distSq = DirectX::SimpleMath::Vector3::DistanceSquared(impactPoint, targetCenter);
			if (distSq <= splashSq)
			{
				DirectX::SimpleMath::Vector3 splashDir = targetCenter - impactPoint;
				if (splashDir.LengthSquared() > 1e-5f) splashDir.Normalize();
				else splashDir = dir;

				float dist = std::sqrt(distSq);
				float falloff = std::clamp(1.0f - (dist / proj.explosionRadius) * 0.5f, 0.5f, 1.0f);
				ApplyHitToTarget(proj, candidate, targetCenter, splashDir, falloff);
			}
		}
	}

	proj.active = false;
}

void ProjectileEmitterComponent::Update(float deltaTime)
{
	ResolveActorManager();
	if (deltaTime <= 0.0f) return;

	for (auto& proj : m_projectiles)
	{
		if (!proj.active) continue;

		proj.lifetime += deltaTime;
		if (proj.lifetime >= proj.maxLifetime)
		{
			if (proj.explosionRadius > 0.0f)
			{
				DetonateProjectile(proj, nullptr, proj.position);
			}
			else
			{
				proj.active = false;
			}
			continue;
		}

		// Homing steering toward tracked target or nearest enemy inside forward cone
		if (proj.homingTurnRate > 0.0f && m_actorManager)
		{
			Actor* target = (proj.targetActorID != INVALID_ACTOR_ID) ? m_actorManager->GetActor(proj.targetActorID) : nullptr;
			if (!IsTargetHostile(target))
			{
				target = FindBestHomingTarget(proj.position, proj.velocity);
				proj.targetActorID = target ? target->GetID() : INVALID_ACTOR_ID;
			}

			if (target)
			{
				if (auto* targetTr = target->GetComponent<TransformComponent>())
				{
					DirectX::SimpleMath::Vector3 targetCenter = targetTr->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 9.0f, 0.0f);
					DirectX::SimpleMath::Vector3 desiredDir = targetCenter - proj.position;
					float speed = proj.velocity.Length();
					if (desiredDir.LengthSquared() > 1e-4f && speed > 1e-3f)
					{
						desiredDir.Normalize();
						DirectX::SimpleMath::Vector3 currentDir = proj.velocity / speed;
						float blend = std::clamp(proj.homingTurnRate * deltaTime, 0.0f, 1.0f);
						DirectX::SimpleMath::Vector3 steered = currentDir + (desiredDir - currentDir) * blend;
						if (steered.LengthSquared() > 1e-5f)
						{
							steered.Normalize();
							proj.velocity = steered * speed;
						}
					}
				}
			}
		}

		if (std::abs(proj.gravityScale) > 1e-4f)
		{
			proj.velocity.y -= 98.0f * proj.gravityScale * deltaTime;
		}

		proj.prevPosition = proj.position;
		proj.position += proj.velocity * deltaTime;

		Actor* directTarget = nullptr;
		DirectX::SimpleMath::Vector3 hitPoint = proj.position;
		if (CheckProjectileHit(proj, directTarget, hitPoint))
		{
			DetonateProjectile(proj, directTarget, hitPoint);
		}
	}
}

void ProjectileEmitterComponent::Draw(
	GameContext& gameContext,
	const DirectX::SimpleMath::Matrix& /*world*/,
	const DirectX::SimpleMath::Matrix& /*view*/,
	const DirectX::SimpleMath::Matrix& /*proj*/
)
{
	if (!gameContext.debugCollisionRenderer) return;

	for (const auto& proj : m_projectiles)
	{
		if (proj.active)
		{
			DrawProjectileOrb(gameContext, proj);
		}
	}
}

void ProjectileEmitterComponent::DrawProjectileOrb(GameContext& gameContext, const ActiveProjectile& proj) const
{
	const float r = std::max(0.5f, proj.radius);
	const DirectX::XMVECTORF32 col = { proj.color.x, proj.color.y, proj.color.z, proj.color.w };
	const DirectX::XMVECTORF32 coreCol = {
		std::min(1.0f, proj.color.x + 0.45f),
		std::min(1.0f, proj.color.y + 0.45f),
		std::min(1.0f, proj.color.z + 0.45f),
		1.0f
	};

	constexpr int kSegments = 16;
	for (int i = 0; i < kSegments; ++i)
	{
		float a1 = (DirectX::XM_2PI / kSegments) * static_cast<float>(i);
		float a2 = (DirectX::XM_2PI / kSegments) * static_cast<float>(i + 1);
		float c1 = cosf(a1), s1 = sinf(a1);
		float c2 = cosf(a2), s2 = sinf(a2);

		// Equatorial ring (XZ)
		gameContext.debugCollisionRenderer->QueueLine(
			proj.position + DirectX::SimpleMath::Vector3(c1 * r, 0.0f, s1 * r),
			proj.position + DirectX::SimpleMath::Vector3(c2 * r, 0.0f, s2 * r),
			col
		);
		// Vertical ring (XY)
		gameContext.debugCollisionRenderer->QueueLine(
			proj.position + DirectX::SimpleMath::Vector3(c1 * r, s1 * r, 0.0f),
			proj.position + DirectX::SimpleMath::Vector3(c2 * r, s2 * r, 0.0f),
			col
		);
		// Orthogonal ring (YZ)
		gameContext.debugCollisionRenderer->QueueLine(
			proj.position + DirectX::SimpleMath::Vector3(0.0f, c1 * r, s1 * r),
			proj.position + DirectX::SimpleMath::Vector3(0.0f, c2 * r, s2 * r),
			coreCol
		);
	}

	// Velocity tail streak
	DirectX::SimpleMath::Vector3 dir = proj.velocity;
	if (dir.LengthSquared() > 1e-4f)
	{
		dir.Normalize();
		float tailLen = r * 4.5f;
		gameContext.debugCollisionRenderer->QueueLine(proj.position, proj.position - dir * tailLen, coreCol);
		gameContext.debugCollisionRenderer->QueueLine(
			proj.position + DirectX::SimpleMath::Vector3(0.0f, r * 0.4f, 0.0f),
			proj.position - dir * (tailLen * 0.7f),
			col
		);
		gameContext.debugCollisionRenderer->QueueLine(
			proj.position - DirectX::SimpleMath::Vector3(0.0f, r * 0.4f, 0.0f),
			proj.position - dir * (tailLen * 0.7f),
			col
		);
	}
}

nlohmann::json ProjectileEmitterComponent::Serialize()
{
	nlohmann::json data = IComponent::Serialize();
	data["DefaultSpeed"] = m_defaultSpeed;
	data["DefaultDamage"] = m_defaultDamage;
	data["DefaultRadius"] = m_defaultRadius;
	data["DefaultHomingRate"] = m_defaultHomingRate;
	data["DefaultColor"] = { m_defaultColor.x, m_defaultColor.y, m_defaultColor.z, m_defaultColor.w };
	return data;
}

void ProjectileEmitterComponent::Deserialize(const nlohmann::json& data)
{
	IComponent::Deserialize(data);
	if (data.contains("DefaultSpeed")) m_defaultSpeed = data["DefaultSpeed"].get<float>();
	if (data.contains("DefaultDamage")) m_defaultDamage = data["DefaultDamage"].get<float>();
	if (data.contains("DefaultRadius")) m_defaultRadius = data["DefaultRadius"].get<float>();
	if (data.contains("DefaultHomingRate")) m_defaultHomingRate = data["DefaultHomingRate"].get<float>();
	if (data.contains("DefaultColor") && data["DefaultColor"].is_array() && data["DefaultColor"].size() == 4)
	{
		m_defaultColor = DirectX::SimpleMath::Color(
			data["DefaultColor"][0].get<float>(),
			data["DefaultColor"][1].get<float>(),
			data["DefaultColor"][2].get<float>(),
			data["DefaultColor"][3].get<float>()
		);
	}
}

#if HEIN_WITH_EDITOR
void ProjectileEmitterComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
	if (ImGui::CollapsingHeader("ProjectileEmitterComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		size_t activeCount = 0;
		for (const auto& p : m_projectiles)
		{
			if (p.active) ++activeCount;
		}
		ImGui::Text("Active Projectiles: %zu / %zu", activeCount, MAX_PROJECTILES);
		ImGui::DragFloat("Default Speed", &m_defaultSpeed, 1.0f, 10.0f, 500.0f);
		ImGui::DragFloat("Default Damage", &m_defaultDamage, 0.5f, 0.0f, 500.0f);
		ImGui::DragFloat("Default Radius", &m_defaultRadius, 0.1f, 0.2f, 20.0f);
		ImGui::DragFloat("Default Homing Rate", &m_defaultHomingRate, 0.1f, 0.0f, 20.0f);
		ImGui::ColorEdit4("Default Color", &m_defaultColor.x);

		if (ImGui::Button("Fire Test Bolt"))
		{
			ProjectileParams params;
			params.speed = m_defaultSpeed;
			params.damage = m_defaultDamage;
			params.radius = m_defaultRadius;
			params.homingTurnRate = m_defaultHomingRate;
			params.color = m_defaultColor;
			if (m_owner)
			{
				if (auto* tr = m_owner->GetComponent<TransformComponent>())
				{
					params.direction = tr->GetForward();
					params.origin = tr->GetPosition() + DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f) + params.direction * 4.0f;
				}
			}
			EmitProjectile(params);
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear Projectiles"))
		{
			Clear();
		}
	}
}
#else
void ProjectileEmitterComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
} // namespace HEIN
