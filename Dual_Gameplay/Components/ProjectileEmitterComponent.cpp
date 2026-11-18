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
#include <unordered_map>

namespace HEIN
{
namespace
{
	void EmitProjectileParticleCue(
		ParticleComponent* pc,
		const std::string& assetPath,
		const std::string& cueName,
		const DirectX::SimpleMath::Vector3& pos,
		const DirectX::SimpleMath::Vector3& dir,
		float intensity,
		bool overrideColor,
		const DirectX::SimpleMath::Color& color)
	{
		if (!pc || cueName.empty()) return;
		const DirectX::SimpleMath::Vector4 tintVec(color.R(), color.G(), color.B(), color.A());
		const DirectX::SimpleMath::Vector4* tintPtr = overrideColor ? &tintVec : nullptr;
		if (!assetPath.empty())
		{
			pc->EmitAssetCue(assetPath, cueName, pos, dir, intensity, DirectX::SimpleMath::Vector3::Zero, tintPtr);
		}
		else
		{
			pc->EmitCue(cueName, pos, dir, intensity, DirectX::SimpleMath::Vector3::Zero, tintPtr);
		}
	}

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

	struct ProceduralBoulderGPUResources
	{
		ID3D11Device* device = nullptr;
		Microsoft::WRL::ComPtr<ID3D11Buffer> vb;
		Microsoft::WRL::ComPtr<ID3D11Buffer> ib;
		Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
		std::unique_ptr<DirectX::BasicEffect> effect;
		UINT indexCount = 0;
		std::unordered_map<std::string, std::unique_ptr<DirectX::Model>> customModels;
	};

	ProceduralBoulderGPUResources& GetProjectileGPUResources(ID3D11Device* device)
	{
		static ProceduralBoulderGPUResources s_res;
		if (!device || s_res.device == device)
		{
			return s_res;
		}

		s_res.device = device;
		s_res.vb.Reset();
		s_res.ib.Reset();
		s_res.inputLayout.Reset();
		s_res.customModels.clear();

		s_res.effect = std::make_unique<DirectX::BasicEffect>(device);
		s_res.effect->SetVertexColorEnabled(true);
		s_res.effect->EnableDefaultLighting();
		s_res.effect->SetAmbientLightColor(DirectX::XMVectorSet(0.28f, 0.16f, 0.12f, 1.0f));
		s_res.effect->SetDiffuseColor(DirectX::XMVectorSet(0.95f, 0.90f, 0.85f, 1.0f));

		void const* shaderByteCode = nullptr;
		size_t byteCodeLength = 0;
		s_res.effect->GetVertexShaderBytecode(&shaderByteCode, &byteCodeLength);
		device->CreateInputLayout(
			DirectX::VertexPositionNormalColor::InputElements,
			DirectX::VertexPositionNormalColor::InputElementCount,
			shaderByteCode,
			byteCodeLength,
			s_res.inputLayout.GetAddressOf()
		);

		// Build subdivided displaced icosphere with outward CW winding for LH D3D11 front faces
		const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
		std::vector<DirectX::SimpleMath::Vector3> unitVerts = {
			{-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
			{ 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
			{ t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
		};
		for (auto& v : unitVerts) v.Normalize();

		struct TriIndices { uint32_t a, b, c; };
		std::vector<TriIndices> tris = {
			{0,11,5}, {0,5,1}, {0,1,7}, {0,7,10}, {0,10,11},
			{1,5,9}, {5,11,4}, {11,10,2}, {10,7,6}, {7,1,8},
			{3,9,4}, {3,4,2}, {3,2,6}, {3,6,8}, {3,8,9},
			{4,9,5}, {2,4,11}, {6,2,10}, {8,6,7}, {9,8,1}
		};

		std::unordered_map<uint64_t, uint32_t> midpointCache;
		auto getMidpoint = [&](uint32_t i0, uint32_t i1) -> uint32_t
		{
			uint32_t lo = std::min(i0, i1);
			uint32_t hi = std::max(i0, i1);
			uint64_t key = (static_cast<uint64_t>(lo) << 32) | hi;
			auto it = midpointCache.find(key);
			if (it != midpointCache.end()) return it->second;

			DirectX::SimpleMath::Vector3 mid = (unitVerts[lo] + unitVerts[hi]) * 0.5f;
			mid.Normalize();
			uint32_t newIdx = static_cast<uint32_t>(unitVerts.size());
			unitVerts.push_back(mid);
			midpointCache[key] = newIdx;
			return newIdx;
		};

		for (int sub = 0; sub < 2; ++sub)
		{
			std::vector<TriIndices> nextTris;
			nextTris.reserve(tris.size() * 4);
			for (const auto& tri : tris)
			{
				uint32_t ab = getMidpoint(tri.a, tri.b);
				uint32_t bc = getMidpoint(tri.b, tri.c);
				uint32_t ca = getMidpoint(tri.c, tri.a);
				nextTris.push_back({ tri.a, ab, ca });
				nextTris.push_back({ tri.b, bc, ab });
				nextTris.push_back({ tri.c, ca, bc });
				nextTris.push_back({ ab, bc, ca });
			}
			tris = std::move(nextTris);
		}

		auto displaceRock = [](const DirectX::SimpleMath::Vector3& n) -> std::pair<DirectX::SimpleMath::Vector3, DirectX::SimpleMath::Vector4>
		{
			const float wave = 0.22f * std::sin(n.x * 3.7f + 0.4f) * std::cos(n.y * 4.1f - 0.3f)
				+ 0.14f * std::cos(n.z * 5.3f + n.x * 2.7f)
				+ 0.08f * std::sin((n.x + n.y + n.z) * 7.1f);
			const float radius = std::clamp(1.0f + wave, 0.72f, 1.28f);
			const float crackHeat = std::clamp((1.02f - radius) / 0.28f, 0.0f, 1.0f);
			DirectX::SimpleMath::Vector4 col(
				0.18f + crackHeat * 0.82f,
				0.14f + crackHeat * 0.28f,
				0.13f - crackHeat * 0.08f,
				1.0f
			);
			return { n * radius, col };
		};

		std::vector<DirectX::VertexPositionNormalColor> vertices;
		std::vector<uint32_t> indices;
		vertices.reserve(tris.size() * 3);
		indices.reserve(tris.size() * 3);

		for (const auto& tri : tris)
		{
			auto d0 = displaceRock(unitVerts[tri.a]);
			auto d1 = displaceRock(unitVerts[tri.b]);
			auto d2 = displaceRock(unitVerts[tri.c]);

			DirectX::SimpleMath::Vector3 centroid = (d0.first + d1.first + d2.first) / 3.0f;
			DirectX::SimpleMath::Vector3 normal = (d1.first - d0.first).Cross(d2.first - d0.first);
			if (normal.Dot(centroid) < 0.0f)
			{
				std::swap(d1, d2);
				normal = -normal;
			}
			if (normal.LengthSquared() > 1e-6f) normal.Normalize();
			else normal = centroid;

			uint32_t base = static_cast<uint32_t>(vertices.size());
			vertices.push_back(DirectX::VertexPositionNormalColor(d0.first, normal, d0.second));
			vertices.push_back(DirectX::VertexPositionNormalColor(d1.first, normal, d1.second));
			vertices.push_back(DirectX::VertexPositionNormalColor(d2.first, normal, d2.second));
			indices.push_back(base + 0);
			indices.push_back(base + 1);
			indices.push_back(base + 2);
		}

		s_res.indexCount = static_cast<UINT>(indices.size());

		D3D11_BUFFER_DESC vbd = {};
		vbd.ByteWidth = static_cast<UINT>(sizeof(DirectX::VertexPositionNormalColor) * vertices.size());
		vbd.Usage = D3D11_USAGE_IMMUTABLE;
		vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		D3D11_SUBRESOURCE_DATA vsd = { vertices.data(), 0, 0 };
		device->CreateBuffer(&vbd, &vsd, s_res.vb.GetAddressOf());

		D3D11_BUFFER_DESC ibd = {};
		ibd.ByteWidth = static_cast<UINT>(sizeof(uint32_t) * indices.size());
		ibd.Usage = D3D11_USAGE_IMMUTABLE;
		ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
		D3D11_SUBRESOURCE_DATA isd = { indices.data(), 0, 0 };
		device->CreateBuffer(&ibd, &isd, s_res.ib.GetAddressOf());

		return s_res;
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
	m_pendingBarrageSpawns.clear();
	m_nextCursor = 0;
	if (m_owner)
	{
		if (auto* ownerVFX = m_owner->GetComponent<ParticleComponent>())
		{
			ownerVFX->ClearAdHocCueInstances();
		}
	}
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
	if (!params.explodeOnGroundContact && m_owner)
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
	slot.flightParticleInterval = (params.flightParticleInterval > 0.005f)
		? params.flightParticleInterval
		: ((m_defaultFlightVFXInterval > 0.005f) ? m_defaultFlightVFXInterval : 0.045f);
	slot.color = params.color;
	slot.impactParticleEffect = params.impactParticleEffect;
	slot.impactSoundCue = params.impactSoundCue;
	slot.modelPath = params.modelPath;
	slot.modelScale = (params.modelScale > 0.05f) ? params.modelScale : 1.0f;
	slot.rotationEulerRad = DirectX::SimpleMath::Vector3::Zero;
	slot.spinAxisSpeedRad = DirectX::SimpleMath::Vector3(
		DirectX::XMConvertToRadians(params.spinAxisSpeedDeg.x),
		DirectX::XMConvertToRadians(params.spinAxisSpeedDeg.y),
		DirectX::XMConvertToRadians(params.spinAxisSpeedDeg.z)
	);
	slot.headParticleCue = !params.headParticleCue.empty() ? params.headParticleCue : m_defaultHeadVFXCue;
	slot.flightParticleCue = !params.flightParticleCue.empty() ? params.flightParticleCue : m_defaultFlightVFXCue;
	slot.impactParticleCue = !params.impactParticleCue.empty()
		? params.impactParticleCue
		: (!m_defaultImpactVFXCue.empty() ? m_defaultImpactVFXCue : std::string("OnDamage"));
	slot.vfxAssetPath = !params.vfxAssetPath.empty() ? params.vfxAssetPath : m_defaultVFXAssetPath;
	slot.overrideVFXColor = params.overrideVFXColor || m_defaultOverrideVFXColor;
	slot.explodeOnGroundContact = params.explodeOnGroundContact;
	slot.groundY = params.groundY;
	slot.targetActorID = params.targetActor ? params.targetActor->GetID() : INVALID_ACTOR_ID;
	slot.active = true;

	if (m_owner && !slot.flightParticleCue.empty())
	{
		if (auto* ownerVFX = m_owner->GetComponent<ParticleComponent>())
		{
			DirectX::SimpleMath::Vector3 trailDir = -dir;
			if (trailDir.LengthSquared() < 1e-4f) trailDir = DirectX::SimpleMath::Vector3::UnitY;
			EmitProjectileParticleCue(
				ownerVFX,
				slot.vfxAssetPath,
				slot.flightParticleCue,
				slot.position,
				trailDir,
				std::clamp(slot.radius * 0.45f, 0.7f, 2.0f),
				slot.overrideVFXColor,
				slot.color
			);
		}
	}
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

void ProjectileEmitterComponent::EmitSkyBarrage(
	const ProjectileParams& baseParams,
	int count,
	float delayStepSec,
	float skyHeight,
	float scatterRadius,
	float forwardDist,
	float fallAngleDeg)
{
	ResolveActorManager();
	const int clampedCount = std::clamp(count, 1, 16);

	DirectX::SimpleMath::Vector3 ownerPos = baseParams.origin;
	DirectX::SimpleMath::Vector3 flatFwd = baseParams.direction;
	float groundY = baseParams.groundY;
	if (m_owner)
	{
		if (auto* tr = m_owner->GetComponent<TransformComponent>())
		{
			ownerPos = tr->GetPosition();
			groundY = ownerPos.y;
			if (flatFwd.LengthSquared() < 1e-4f) flatFwd = tr->GetForward();
		}
	}
	flatFwd.y = 0.0f;
	if (flatFwd.LengthSquared() > 1e-4f) flatFwd.Normalize();
	else flatFwd = DirectX::SimpleMath::Vector3::UnitZ;

	// Aim horizontally toward locked target if present, otherwise caster facing direction
	DirectX::SimpleMath::Vector3 aimFwd = flatFwd;
	if (baseParams.targetActor)
	{
		if (auto* targetTr = baseParams.targetActor->GetComponent<TransformComponent>())
		{
			const DirectX::SimpleMath::Vector3 targetPos = targetTr->GetPosition();
			groundY = targetPos.y;
			DirectX::SimpleMath::Vector3 toTarget = targetPos - ownerPos;
			toTarget.y = 0.0f;
			if (toTarget.LengthSquared() > 1e-4f)
			{
				toTarget.Normalize();
				aimFwd = toTarget;
			}
		}
	}

	// Anchor portal spawn center directly using Forward Distance from caster
	const float clampedForwardDist = std::clamp(forwardDist, -100.0f, 100.0f);
	DirectX::SimpleMath::Vector3 portalCenter = ownerPos + aimFwd * clampedForwardDist;
	portalCenter.y = groundY;

	const float clampedAngleDeg = std::clamp(fallAngleDeg > 0.0f ? fallAngleDeg : 48.0f, 5.0f, 90.0f);
	const float angleRad = DirectX::XMConvertToRadians(clampedAngleDeg);
	DirectX::SimpleMath::Vector3 shotDir =
		aimFwd * std::cos(angleRad) - DirectX::SimpleMath::Vector3::UnitY * std::sin(angleRad);
	if (shotDir.LengthSquared() > 1e-4f) shotDir.Normalize();
	else shotDir = -DirectX::SimpleMath::Vector3::UnitY;

	for (int i = 0; i < clampedCount; ++i)
	{
		const float angle = (clampedCount > 1)
			? (DirectX::XM_2PI * static_cast<float>(i) / static_cast<float>(clampedCount)) + 0.35f
			: 0.0f;
		const float ringDist = (i == 0 && clampedCount > 2) ? (scatterRadius * 0.20f) : (scatterRadius * (0.65f + 0.35f * ((i % 2) ? 1.0f : 0.7f)));
		const float ox = std::cos(angle) * ringDist;
		const float oz = std::sin(angle) * ringDist;

		const float spawnHeight = std::max(1.0f, skyHeight + static_cast<float>(i % 3) * 3.5f);
		DirectX::SimpleMath::Vector3 spawnSkyPos = portalCenter + DirectX::SimpleMath::Vector3(ox, spawnHeight, oz);

		ProjectileParams p = baseParams;
		p.origin = spawnSkyPos;
		p.direction = shotDir;
		p.explodeOnGroundContact = true;
		p.groundY = groundY;
		if (p.portalParticleCue.empty())
		{
			p.portalParticleCue = m_defaultPortalVFXCue;
		}

		if (delayStepSec <= 0.001f || i == 0)
		{
			if (!p.portalParticleCue.empty() && m_owner)
			{
				if (auto* pc = m_owner->GetComponent<ParticleComponent>())
				{
					const std::string& portalAsset = !p.vfxAssetPath.empty() ? p.vfxAssetPath : m_defaultVFXAssetPath;
					const bool tintPortal = p.overrideVFXColor || m_defaultOverrideVFXColor;
					EmitProjectileParticleCue(pc, portalAsset, p.portalParticleCue, spawnSkyPos, DirectX::SimpleMath::Vector3::UnitY, 1.0f, tintPortal, p.color);
				}
			}
			EmitProjectile(p);
		}
		else
		{
			PendingBarrageSpawn pending;
			pending.params = p;
			pending.delayRemaining = delayStepSec * static_cast<float>(i);
			m_pendingBarrageSpawns.push_back(pending);
		}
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
	else if (m_owner && !proj.impactSoundCue.empty())
	{
		if (auto* soundComp = m_owner->GetComponent<SoundComponent>())
		{
			soundComp->PlayCueOrFallbackPath(proj.impactSoundCue, AudioBus::CombatSFX, 1.0f);
		}
	}

	if (!proj.impactParticleCue.empty())
	{
		ParticleComponent* vfxComp = m_owner ? m_owner->GetComponent<ParticleComponent>() : nullptr;
		if (!vfxComp && directTarget) vfxComp = directTarget->GetComponent<ParticleComponent>();
		if (vfxComp)
		{
			EmitProjectileParticleCue(vfxComp, proj.vfxAssetPath, proj.impactParticleCue, impactPoint, DirectX::SimpleMath::Vector3::UnitY, 1.25f, proj.overrideVFXColor, proj.color);
		}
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

	ParticleComponent* ownerVFX = m_owner ? m_owner->GetComponent<ParticleComponent>() : nullptr;

	for (size_t i = 0; i < m_pendingBarrageSpawns.size(); )
	{
		m_pendingBarrageSpawns[i].delayRemaining -= deltaTime;
		if (m_pendingBarrageSpawns[i].delayRemaining <= 0.0f)
		{
			ProjectileParams spawnParams = m_pendingBarrageSpawns[i].params;
			m_pendingBarrageSpawns.erase(m_pendingBarrageSpawns.begin() + static_cast<ptrdiff_t>(i));
			if (ownerVFX && !spawnParams.portalParticleCue.empty())
			{
				const std::string& portalAsset = !spawnParams.vfxAssetPath.empty() ? spawnParams.vfxAssetPath : m_defaultVFXAssetPath;
				const bool tintPortal = spawnParams.overrideVFXColor || m_defaultOverrideVFXColor;
				EmitProjectileParticleCue(ownerVFX, portalAsset, spawnParams.portalParticleCue, spawnParams.origin, DirectX::SimpleMath::Vector3::UnitY, 1.0f, tintPortal, spawnParams.color);
			}
			EmitProjectile(spawnParams);
		}
		else
		{
			++i;
		}
	}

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

		proj.rotationEulerRad += proj.spinAxisSpeedRad * deltaTime;
		proj.prevPosition = proj.position;
		proj.position += proj.velocity * deltaTime;

		if (ownerVFX && !proj.flightParticleCue.empty())
		{
			proj.trailEmitAccumulator += deltaTime;
			const float interval = (proj.flightParticleInterval > 0.005f) ? proj.flightParticleInterval : 0.045f;
			if (proj.trailEmitAccumulator >= interval)
			{
				proj.trailEmitAccumulator = std::fmod(proj.trailEmitAccumulator, interval);
				DirectX::SimpleMath::Vector3 trailDir = -proj.velocity;
				if (trailDir.LengthSquared() < 1e-4f) trailDir = DirectX::SimpleMath::Vector3::UnitY;
				EmitProjectileParticleCue(
					ownerVFX,
					proj.vfxAssetPath,
					proj.flightParticleCue,
					proj.position,
					trailDir,
					std::clamp(proj.radius * 0.45f, 0.7f, 2.0f),
					proj.overrideVFXColor,
					proj.color
				);
			}
		}

		if (proj.explodeOnGroundContact && proj.position.y <= proj.groundY + std::max(0.5f, proj.radius * 0.45f))
		{
			DirectX::SimpleMath::Vector3 groundHit(proj.position.x, proj.groundY + 0.25f, proj.position.z);
			DetonateProjectile(proj, nullptr, groundHit);
			continue;
		}

		Actor* directTarget = nullptr;
		DirectX::SimpleMath::Vector3 hitPoint = proj.position;
		if (CheckProjectileHit(proj, directTarget, hitPoint))
		{
			DetonateProjectile(proj, directTarget, hitPoint);
		}
	}
}

void ProjectileEmitterComponent::LateUpdate(float /*deltaTime*/)
{
	ParticleComponent* ownerVFX = m_owner ? m_owner->GetComponent<ParticleComponent>() : nullptr;
	if (!ownerVFX) return;

	ownerVFX->ClearAdHocCueInstances();
	struct HeadBatchGroup
	{
		std::string assetPath;
		std::string cueName;
		bool overrideColor = false;
		DirectX::SimpleMath::Vector4 color = DirectX::SimpleMath::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
		std::vector<ParticleComponent::AdHocParticleInstance> instances;
	};
	std::vector<HeadBatchGroup> headBatches;
	for (size_t i = 0; i < m_projectiles.size(); ++i)
	{
		const auto& proj = m_projectiles[i];
		if (!proj.active || proj.headParticleCue.empty()) continue;

		ParticleComponent::AdHocParticleInstance inst;
		inst.position   = proj.position;
		inst.velocity   = proj.velocity;
		inst.sizeScale  = std::max(0.5f, proj.radius * 0.5f);
		inst.elapsedAge = proj.lifetime;
		inst.randomSeed = static_cast<float>(i) / static_cast<float>(MAX_PROJECTILES);

		const DirectX::SimpleMath::Vector4 tintVec(proj.color.R(), proj.color.G(), proj.color.B(), proj.color.A());
		HeadBatchGroup* targetBatch = nullptr;
		for (auto& batch : headBatches)
		{
			if (batch.assetPath == proj.vfxAssetPath &&
				batch.cueName == proj.headParticleCue &&
				batch.overrideColor == proj.overrideVFXColor &&
				(!batch.overrideColor || batch.color == tintVec))
			{
				targetBatch = &batch;
				break;
			}
		}
		if (!targetBatch)
		{
			HeadBatchGroup newBatch;
			newBatch.assetPath = proj.vfxAssetPath;
			newBatch.cueName = proj.headParticleCue;
			newBatch.overrideColor = proj.overrideVFXColor;
			newBatch.color = tintVec;
			headBatches.push_back(std::move(newBatch));
			targetBatch = &headBatches.back();
		}
		targetBatch->instances.push_back(inst);
	}
	for (const auto& batch : headBatches)
	{
		const DirectX::SimpleMath::Vector4* tintPtr = batch.overrideColor ? &batch.color : nullptr;
		ownerVFX->SetAdHocCueInstances(batch.cueName, batch.instances, batch.assetPath, tintPtr);
	}
}

void ProjectileEmitterComponent::Draw(
	GameContext& gameContext,
	const DirectX::SimpleMath::Matrix& /*world*/,
	const DirectX::SimpleMath::Matrix& view,
	const DirectX::SimpleMath::Matrix& proj
)
{
	for (const auto& p : m_projectiles)
	{
		if (!p.active) continue;

		if (!p.modelPath.empty())
		{
			DrawProjectile3DMesh(gameContext, p, view, proj);
		}
		else if (gameContext.debugCollisionRenderer && (gameContext.showColliders || m_drawDebugWireframe || (p.headParticleCue.empty() && p.flightParticleCue.empty())))
		{
			DrawProjectileOrb(gameContext, p);
		}
	}
}

void ProjectileEmitterComponent::DrawProjectile3DMesh(
	GameContext& gameContext,
	const ActiveProjectile& proj,
	const DirectX::SimpleMath::Matrix& view,
	const DirectX::SimpleMath::Matrix& projMat) const
{
	ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
	ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
	if (!device || !context) return;

	auto& res = GetProjectileGPUResources(device);

	const float meshScale = std::max(0.25f, proj.radius * proj.modelScale);
	const DirectX::SimpleMath::Matrix worldMat =
		DirectX::SimpleMath::Matrix::CreateScale(meshScale)
		* DirectX::SimpleMath::Matrix::CreateFromYawPitchRoll(proj.rotationEulerRad.y, proj.rotationEulerRad.x, proj.rotationEulerRad.z)
		* DirectX::SimpleMath::Matrix::CreateTranslation(proj.position);

	ID3D11DepthStencilState* prevDSS = nullptr;
	UINT prevStencilRef = 0;
	ID3D11BlendState* prevBS = nullptr;
	FLOAT prevBlendFactor[4] = {};
	UINT prevSampleMask = 0xFFFFFFFF;
	ID3D11RasterizerState* prevRS = nullptr;
	context->OMGetDepthStencilState(&prevDSS, &prevStencilRef);
	context->OMGetBlendState(&prevBS, prevBlendFactor, &prevSampleMask);
	context->RSGetState(&prevRS);

	context->OMSetDepthStencilState(gameContext.commonStates.DepthDefault(), 0);
	context->OMSetBlendState(gameContext.commonStates.Opaque(), nullptr, 0xFFFFFFFF);
	context->RSSetState(gameContext.commonStates.CullCounterClockwise());

	auto restoreRenderStates = [&]()
	{
		context->OMSetDepthStencilState(prevDSS, prevStencilRef);
		context->OMSetBlendState(prevBS, prevBlendFactor, prevSampleMask);
		context->RSSetState(prevRS);
		if (prevDSS) prevDSS->Release();
		if (prevBS) prevBS->Release();
		if (prevRS) prevRS->Release();
	};

	if (proj.modelPath.rfind("procedural:", 0) != 0)
	{
		auto it = res.customModels.find(proj.modelPath);
		if (it == res.customModels.end())
		{
			std::wstring wPath = HEIN::StringUtils::ToWString(proj.modelPath);
			std::vector<std::wstring> candidates = { wPath, L"Dual/" + wPath, L"../Dual/" + wPath };
			std::unique_ptr<DirectX::Model> loaded;
			DirectX::EffectFactory fxFactory(device);
			for (const auto& cand : candidates)
			{
				if (!std::filesystem::exists(cand)) continue;
				try
				{
					const auto parentDir = std::filesystem::path(cand).parent_path();
					if (!parentDir.empty())
					{
						fxFactory.SetDirectory(parentDir.c_str());
					}
					if (cand.size() >= 4 && _wcsicmp(cand.c_str() + cand.size() - 4, L".cmo") == 0)
					{
						loaded = DirectX::Model::CreateFromCMO(device, cand.c_str(), fxFactory);
					}
					else
					{
						loaded = DirectX::Model::CreateFromSDKMESH(device, cand.c_str(), fxFactory);
					}
					if (loaded) break;
				}
				catch (...)
				{
				}
			}
			it = res.customModels.emplace(proj.modelPath, std::move(loaded)).first;
		}

		if (it != res.customModels.end() && it->second)
		{
			it->second->Draw(context, gameContext.commonStates, worldMat, view, projMat);
			restoreRenderStates();
			return;
		}
	}

	if (!res.vb || !res.ib || !res.inputLayout || !res.effect || res.indexCount == 0)
	{
		restoreRenderStates();
		if (gameContext.debugCollisionRenderer) DrawProjectileOrb(gameContext, proj);
		return;
	}

	res.effect->SetWorld(worldMat);
	res.effect->SetView(view);
	res.effect->SetProjection(projMat);
	res.effect->SetEmissiveColor(DirectX::XMVectorSet(
		proj.color.x * 0.35f,
		proj.color.y * 0.35f,
		proj.color.z * 0.35f,
		1.0f
	));
	res.effect->Apply(context);

	context->IASetInputLayout(res.inputLayout.Get());
	UINT stride = sizeof(DirectX::VertexPositionNormalColor);
	UINT offset = 0;
	context->IASetVertexBuffers(0, 1, res.vb.GetAddressOf(), &stride, &offset);
	context->IASetIndexBuffer(res.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->DrawIndexed(res.indexCount, 0, 0);
	restoreRenderStates();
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
	data["DefaultHeadVFXCue"] = m_defaultHeadVFXCue;
	data["DefaultFlightVFXCue"] = m_defaultFlightVFXCue;
	data["DefaultFlightVFXInterval"] = m_defaultFlightVFXInterval;
	data["DefaultImpactVFXCue"] = m_defaultImpactVFXCue;
	data["DefaultPortalVFXCue"] = m_defaultPortalVFXCue;
	data["DefaultVFXAssetPath"] = m_defaultVFXAssetPath;
	data["DefaultOverrideVFXColor"] = m_defaultOverrideVFXColor;
	data["DrawDebugWireframe"] = m_drawDebugWireframe;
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
	if (data.contains("DefaultHeadVFXCue") && data["DefaultHeadVFXCue"].is_string())
		m_defaultHeadVFXCue = data["DefaultHeadVFXCue"].get<std::string>();
	if (data.contains("DefaultFlightVFXCue") && data["DefaultFlightVFXCue"].is_string())
		m_defaultFlightVFXCue = data["DefaultFlightVFXCue"].get<std::string>();
	if (data.contains("DefaultFlightVFXInterval") && data["DefaultFlightVFXInterval"].is_number())
		m_defaultFlightVFXInterval = data["DefaultFlightVFXInterval"].get<float>();
	if (data.contains("DefaultImpactVFXCue") && data["DefaultImpactVFXCue"].is_string())
		m_defaultImpactVFXCue = data["DefaultImpactVFXCue"].get<std::string>();
	if (data.contains("DefaultPortalVFXCue") && data["DefaultPortalVFXCue"].is_string())
		m_defaultPortalVFXCue = data["DefaultPortalVFXCue"].get<std::string>();
	if (data.contains("DefaultVFXAssetPath") && data["DefaultVFXAssetPath"].is_string())
		m_defaultVFXAssetPath = data["DefaultVFXAssetPath"].get<std::string>();
	if (data.contains("DefaultOverrideVFXColor") && data["DefaultOverrideVFXColor"].is_boolean())
		m_defaultOverrideVFXColor = data["DefaultOverrideVFXColor"].get<bool>();
	if (data.contains("DrawDebugWireframe") && data["DrawDebugWireframe"].is_boolean())
		m_drawDebugWireframe = data["DrawDebugWireframe"].get<bool>();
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

		auto editCueInput = [](const char* label, std::string& dst)
		{
			char buf[128] = {};
			strncpy_s(buf, dst.c_str(), sizeof(buf) - 1);
			if (ImGui::InputText(label, buf, sizeof(buf)))
			{
				dst = buf;
			}
		};
		editCueInput("Default Head VFX Cue", m_defaultHeadVFXCue);
		editCueInput("Default Flight VFX Cue", m_defaultFlightVFXCue);
		ImGui::DragFloat("Default Flight VFX Interval", &m_defaultFlightVFXInterval, 0.005f, 0.01f, 0.5f, "%.3fs");
		editCueInput("Default Impact VFX Cue", m_defaultImpactVFXCue);
		editCueInput("Default Portal VFX Cue", m_defaultPortalVFXCue);
		editCueInput("Default VFX Asset Path", m_defaultVFXAssetPath);
		ImGui::Checkbox("Override VFX Color From Default Color", &m_defaultOverrideVFXColor);
		ImGui::Checkbox("Draw Debug Wireframe", &m_drawDebugWireframe);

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
