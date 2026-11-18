#pragma once

#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace HEIN {

class ActorManager;

struct ProjectileParams {
    DirectX::SimpleMath::Vector3 origin = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 direction = DirectX::SimpleMath::Vector3::UnitZ;
    float speed = 120.0f;
    float gravityScale = 0.0f;
    float homingTurnRate = 3.5f;
    float radius = 2.0f;
    float damage = 18.0f;
    float knockbackForce = 12.0f;
    float maxLifetime = 3.0f;
    float explosionRadius = 0.0f;
    DirectX::SimpleMath::Color color = DirectX::SimpleMath::Color(0.25f, 0.7f, 1.0f, 1.0f);
    std::string impactParticleEffect = "HitSpark";
    std::string impactSoundCue = "Clash_Parry";
    std::string modelPath = "";
    float modelScale = 1.0f;
    DirectX::SimpleMath::Vector3 spinAxisSpeedDeg = DirectX::SimpleMath::Vector3::Zero;
    std::string headParticleCue = "";
    std::string flightParticleCue = "";
    float flightParticleInterval = 0.045f;
    std::string impactParticleCue = "OnDamage";
    std::string portalParticleCue = "";
    std::string vfxAssetPath = "";
    bool overrideVFXColor = false;
    bool explodeOnGroundContact = false;
    float groundY = 0.0f;
    Actor* targetActor = nullptr;
};

struct ActiveProjectile {
    DirectX::SimpleMath::Vector3 position = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 velocity = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 prevPosition = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 rotationEulerRad = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 spinAxisSpeedRad = DirectX::SimpleMath::Vector3::Zero;
    float gravityScale = 0.0f;
    float homingTurnRate = 0.0f;
    float radius = 2.0f;
    float modelScale = 1.0f;
    float damage = 18.0f;
    float knockbackForce = 12.0f;
    float lifetime = 0.0f;
    float maxLifetime = 3.0f;
    float explosionRadius = 0.0f;
    float trailEmitAccumulator = 0.0f;
    float flightParticleInterval = 0.045f;
    DirectX::SimpleMath::Color color = DirectX::SimpleMath::Color(0.25f, 0.7f, 1.0f, 1.0f);
    std::string impactParticleEffect = "HitSpark";
    std::string impactSoundCue = "Clash_Parry";
    std::string modelPath = "";
    std::string headParticleCue = "";
    std::string flightParticleCue = "";
    std::string impactParticleCue = "OnDamage";
    std::string vfxAssetPath = "";
    bool overrideVFXColor = false;
    bool explodeOnGroundContact = false;
    float groundY = 0.0f;
    ActorID targetActorID = INVALID_ACTOR_ID;
    bool active = false;
};

struct PendingBarrageSpawn {
    ProjectileParams params;
    float delayRemaining = 0.0f;
};

class ProjectileEmitterComponent : public IComponent {
public:
    static constexpr size_t MAX_PROJECTILES = 32;

private:
    ActorManager* m_actorManager = nullptr;
    std::array<ActiveProjectile, MAX_PROJECTILES> m_projectiles{};
    std::vector<PendingBarrageSpawn> m_pendingBarrageSpawns;
    size_t m_nextCursor = 0;
    float m_defaultSpeed = 120.0f;
    float m_defaultDamage = 18.0f;
    float m_defaultRadius = 2.0f;
    float m_defaultHomingRate = 3.5f;
    DirectX::SimpleMath::Color m_defaultColor = DirectX::SimpleMath::Color(0.25f, 0.7f, 1.0f, 1.0f);
    std::string m_defaultHeadVFXCue;
    std::string m_defaultFlightVFXCue;
    float m_defaultFlightVFXInterval = 0.045f;
    std::string m_defaultImpactVFXCue = "OnDamage";
    std::string m_defaultPortalVFXCue;
    std::string m_defaultVFXAssetPath;
    bool m_defaultOverrideVFXColor = false;
    bool m_drawDebugWireframe = false;

public:
    ProjectileEmitterComponent(Actor* owner, ActorManager* actorManager = nullptr);
    virtual ~ProjectileEmitterComponent() override = default;
    void SetActorManager(ActorManager* actorManager) noexcept { m_actorManager = actorManager; }
    ActorManager* GetActorManager() const noexcept { return m_actorManager; }
    void EmitProjectile(const ProjectileParams& params);
    void EmitProjectileBurst(const ProjectileParams& baseParams, int count, float spreadAngleDeg);
    void EmitSkyBarrage(
        const ProjectileParams& baseParams,
        int count,
        float delayStepSec,
        float skyHeight,
        float scatterRadius,
        float forwardDist = 8.0f,
        float fallAngleDeg = 48.0f
    );
    void Clear();
    bool HasActiveProjectiles() const;
    bool HasWorldSpaceDynamicDraw() const override { return HasActiveProjectiles() || !m_pendingBarrageSpawns.empty(); }
    void Start() override;
    void Update(float deltaTime) override;
    void LateUpdate(float deltaTime) override;
    void Draw(GameContext& gameContext, const DirectX::SimpleMath::Matrix& world, const DirectX::SimpleMath::Matrix& view, const DirectX::SimpleMath::Matrix& proj) override;
    std::string GetComponentName() const override { return "ProjectileEmitterComponent"; }
    nlohmann::json Serialize() override;
    void Deserialize(const nlohmann::json& data) override;
    void OnInspectorGUI(GameContext& gameContext) override;

private:
    ActorManager* ResolveActorManager();
    bool IsTargetHostile(Actor* candidate) const;
    Actor* FindBestHomingTarget(const DirectX::SimpleMath::Vector3& pos, const DirectX::SimpleMath::Vector3& dir) const;
    bool CheckProjectileHit(ActiveProjectile& proj, Actor*& outDirectHitTarget, DirectX::SimpleMath::Vector3& outHitPoint);
    void ApplyHitToTarget(const ActiveProjectile& proj, Actor* target, const DirectX::SimpleMath::Vector3& impactPoint, const DirectX::SimpleMath::Vector3& impactDir, float damageScale = 1.0f);
    void DetonateProjectile(ActiveProjectile& proj, Actor* directTarget, const DirectX::SimpleMath::Vector3& impactPoint);
    void DrawProjectileOrb(GameContext& gameContext, const ActiveProjectile& proj) const;
    void DrawProjectile3DMesh(
        GameContext& gameContext,
        const ActiveProjectile& proj,
        const DirectX::SimpleMath::Matrix& view,
        const DirectX::SimpleMath::Matrix& projMat
    ) const;
};

}