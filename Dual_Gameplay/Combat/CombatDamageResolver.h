#pragma once

#include "Framework/GameConstants.h"
#include "SimpleMath.h"
#include <string>

namespace HEIN
{
	class Actor;
	class DamageDealerComponent;

	/**
	 * @brief Data-driven description of an incoming combat hit from melee, projectiles, or shockwaves.
	 */
	struct CombatHitRequest
	{
		Actor* attacker = nullptr;
		Actor* victim = nullptr;
		DamageDealerComponent* dealer = nullptr;

		float baseDamage = 0.0f;
		float baseStaminaDamage = GameConstants::Combat::DefaultStaminaDamage;
		float minGuardStaminaCost = 0.0f;
		float knockbackForce = GameConstants::Combat::DefaultKnockbackForce;

		bool hasImpactPoint = false;
		DirectX::SimpleMath::Vector3 impactPoint = DirectX::SimpleMath::Vector3::Zero;
		bool hasImpactDir = false;
		DirectX::SimpleMath::Vector3 impactDir = DirectX::SimpleMath::Vector3::Zero;
		bool hasExplicitImpulse = false;
		DirectX::SimpleMath::Vector3 explicitImpulse = DirectX::SimpleMath::Vector3::Zero;
		bool useMassWeightedFallback = false;

		bool respectBlockCooldown = false;
		bool allowGuard = true;
		bool allowDeflectAndParry = true;
		bool isUnblockable = false;
		bool isHeavyAttack = false;
		bool isComboFinisher = false;
		bool isGuardCounterAttack = false;
		bool applyDamageDirectly = true;
		bool applyAntiComboBurst = true;
		bool changeStunStateDirectly = true;
		bool triggerStunOnUnblocked = true;
		float blockedChipMultiplier = 0.0f;
		float vfxIntensityOverride = 0.0f;
		std::string customImpactParticleCue = "";
		std::string customImpactSoundCue = "";
	};

	/**
	 * @brief Outcome summary produced by CombatDamageResolver::ResolveHit.
	 */
	struct CombatHitResult
	{
		bool ignored = false;
		bool shouldCallerApplyDamage = true;
		bool isBlocked = false;
		bool isParried = false;
		bool isGuardBroken = false;
		float finalDamage = 0.0f;
	};

	/**
	 * @brief Unified, capability-driven combat hit, guard, deflect, stagger, impulse, and impact FX resolver.
	 */
	class CombatDamageResolver
	{
	public:
		static CombatHitResult ResolveHit(const CombatHitRequest& request);

		static bool ResolveMeleeInterceptor(
			Actor* attacker,
			Actor* victim,
			DamageDealerComponent* dealer,
			float& inOutDamage
		);
	};
}
