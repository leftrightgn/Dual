#pragma once

#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <array>
#include <cstdint>
#include <string>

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
    Actor* targetActor = nullptr;
};

struct ActiveProjectile {
    DirectX::SimpleMath::Vector3 position = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 velocity = DirectX::SimpleMath::Vector3::Zero;
    DirectX::SimpleMath::Vector3 prevPosition = DirectX::SimpleMath::Vector3::Zero;
    float gravityScale = 0.0f;
    float homingTurnRate = 0.0f;
    float radius = 2.0f;
    float damage = 18.0f;
    float knockbackForce = 12.0f;
    float lifetime = 0.0f;
    float maxLifetime = 3.0f;
    float explosionRadius = 0.0f;
    float trailEmitAccumulator = 0.0f;
    DirectX::SimpleMath::Color color = DirectX::SimpleMath::Color(0.25f, 0.7f, 1.0f, 1.0f);
    std::string impactParticleEffect = "HitSpark";
    std::string impactSoundCue = "Clash_Parry";
    ActorID targetActorID = INVALID_ACTOR_ID;
    bool active = false;
};

class ProjectileEmitterComponent : public IComponent {
public:
    static constexpr size_t MAX_PROJECTILES = 32;

private:
    ActorManager* m_actorManager = nullptr;
    std::array<ActiveProjectile, MAX_PROJECTILES> m_projectiles{};
    size_t m_nextCursor = 0;
    float m_defaultSpeed = 120.0f;
    float m_defaultDamage = 18.0f;
    float m_defaultRadius = 2.0f;
    float m_defaultHomingRate = 3.5f;
    DirectX::SimpleMath::Color m_defaultColor = DirectX::SimpleMath::Color(0.25f, 0.7f, 1.0f, 1.0f);

public:
    ProjectileEmitterComponent(Actor* owner, ActorManager* actorManager = nullptr);
    virtual ~ProjectileEmitterComponent() override = default;
    void SetActorManager(ActorManager* actorManager) noexcept { m_actorManager = actorManager; }
    ActorManager* GetActorManager() const noexcept { return m_actorManager; }
    void EmitProjectile(const ProjectileParams& params);
    void EmitProjectileBurst(const ProjectileParams& baseParams, int count, float spreadAngleDeg);
    void Clear();
    bool HasActiveProjectiles() const;
    bool HasWorldSpaceDynamicDraw() const override { return HasActiveProjectiles(); }
    void Start() override;
    void Update(float deltaTime) override;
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
};

}