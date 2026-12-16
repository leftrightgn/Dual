#pragma once
#include "../../External/Engine/Common/Event.h"
#include <functional>
#include <cstdint>
#include <SimpleMath.h>

namespace HEIN
{
	class Actor;
	class ActorManager;
	class DamageDealerComponent;

	class DamageSystem
	{
	public:
		using DamageInterceptorFunc = std::function<bool(Actor* attacker, Actor* victim, DamageDealerComponent* dealer, float& damage)>;
		inline static DamageInterceptorFunc s_damageInterceptor = nullptr;
		static void SetDamageInterceptor(DamageInterceptorFunc interceptor) { s_damageInterceptor = std::move(interceptor); }

		static DamageSystem& GetInstance()
		{
			static DamageSystem s_instance;
			return s_instance;
		}

		DamageSystem() = default;
		~DamageSystem() = default;

		void HandlTriggerHit(const HEIN::TriggerEventPayLoad& payLoad, class ActorManager& actorManager);
	};
}
