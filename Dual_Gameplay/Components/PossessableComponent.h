#pragma once
#include "../../External/Engine/Components/IComponent.h"
#include "SimpleMath.h"
#include <string>

namespace HEIN
{
	class Actor;

	/**
	 * @class PossessableComponent
	 * @brief Identifies an entity body as a vessel that can be possessed by the player ghost.
	 */
	class PossessableComponent : public HEIN::IComponent
	{
	private:
		float m_possessRadius = 25.0f;
		bool m_isOccupied = false;
		bool m_isRegistered = false;
		bool m_startRegistered = false;
		float m_swapSurgeDuration = 3.0f;
		float m_swapSurgeDamageMultiplier = 1.30f;
		float m_nearMissSurgeDamageMultiplier = 1.60f;
		float m_swapSurgeStaminaMultiplier = 1.45f;
		float m_slingshotRange = 0.0f;
		float m_swapCooldown = 1.50f;
		float m_cancelAimCooldown = 0.55f;
		// Per-vessel Soul Sling tether anchor offset and aiming arc height (configurable in Inspector).
		DirectX::SimpleMath::Vector3 m_tetherOffset = DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f);
		float m_tetherArcLift = 5.5f;
		std::string m_dormantAnimation = "Idle";

	public:
		PossessableComponent(Actor* owner);
		~PossessableComponent() override;

		void Update(float /*deltaTime*/) override {}

		float GetPossessRadius() const { return m_possessRadius; }
		void SetPossessRadius(float radius) { m_possessRadius = radius; }

		bool IsOccupied() const { return m_isOccupied; }
		void SetOccupied(bool occupied) { m_isOccupied = occupied; }

		bool IsRegistered() const { return m_isRegistered; }
		void SetRegistered(bool registered) { m_isRegistered = registered; }

		bool GetStartRegistered() const { return m_startRegistered; }
		void SetStartRegistered(bool startRegistered) { m_startRegistered = startRegistered; }

		float GetSwapSurgeDuration() const { return m_swapSurgeDuration; }
		void SetSwapSurgeDuration(float duration) { m_swapSurgeDuration = duration; }

		float GetSwapSurgeDamageMultiplier() const { return m_swapSurgeDamageMultiplier; }
		void SetSwapSurgeDamageMultiplier(float mult) { m_swapSurgeDamageMultiplier = mult; }

		float GetNearMissSurgeDamageMultiplier() const { return m_nearMissSurgeDamageMultiplier; }
		void SetNearMissSurgeDamageMultiplier(float mult) { m_nearMissSurgeDamageMultiplier = mult; }

		float GetSwapSurgeStaminaMultiplier() const { return m_swapSurgeStaminaMultiplier; }
		void SetSwapSurgeStaminaMultiplier(float mult) { m_swapSurgeStaminaMultiplier = mult; }

		float GetSlingshotRange() const { return m_slingshotRange; }
		void SetSlingshotRange(float range) { m_slingshotRange = range; }

		float GetSwapCooldown() const { return m_swapCooldown; }
		void SetSwapCooldown(float cooldown) { m_swapCooldown = cooldown; }

		float GetCancelAimCooldown() const { return m_cancelAimCooldown; }
		void SetCancelAimCooldown(float cooldown) { m_cancelAimCooldown = cooldown; }

		const DirectX::SimpleMath::Vector3& GetTetherOffset() const { return m_tetherOffset; }
		void SetTetherOffset(const DirectX::SimpleMath::Vector3& offset) { m_tetherOffset = offset; }

		float GetTetherArcLift() const { return m_tetherArcLift; }
		void SetTetherArcLift(float lift) { m_tetherArcLift = lift; }

		const std::string& GetDormantAnimation() const { return m_dormantAnimation; }
		void SetDormantAnimation(const std::string& animName) { m_dormantAnimation = animName; }

		// Plays the configured dormant clip on the owner's AnimatorComponent and disables locomotion overrides.
		void ApplyDormantAnimation(float blendDuration = 0.0f) const;

		std::string GetComponentName() const override { return "PossessableComponent"; }

		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;
	};
}
