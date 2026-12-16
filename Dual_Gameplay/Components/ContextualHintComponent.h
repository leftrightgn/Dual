#pragma once
#include "SimpleMath.h"
#include "SpriteBatch.h"
#include "SpriteFont.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/Message/IObserver.h"
#include <memory>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace HEIN
{
	enum class HintTriggerKind : int
	{
		None = 0,
		GhostPossess = 1,
		StaminaLocked = 2,
		InCombatNoLockOn = 3,
		TookUnblockedHits = 4,
		HasMultipleVessels = 5,
		VesselsTooCloseOnSling = 6,
		HasSpellChannel = 7,
		MoveBasic = 8,
		SprintBasic = 9,
		JumpBasic = 10,
		DodgeBasic = 11,
		MageCastSpell = 12,
		CombatAttack = 13,
		CombatBlock = 14,
		CombatSoulSling = 15
	};

	struct HintRule
	{
		std::string id;
		HintTriggerKind triggerKind = HintTriggerKind::None;
		std::string keyGlyph;
		std::string message;
		float hesitationDelay = 2.0f;
		float minDisplayDuration = 2.2f;
		Message::MessageID completionMessageID = 0;
		bool enabled = true;
		bool completed = false;
	};

	struct DiscoveryCalloutRule
	{
		std::string id;
		Message::MessageID messageID = 0;
		std::string title;
		std::string detail;
		DirectX::SimpleMath::Vector4 accentColor = DirectX::SimpleMath::Vector4(0.98f, 0.84f, 0.42f, 1.0f);
		float duration = 2.5f;
		bool enabled = true;
	};

	struct HintObservationContext
	{
		bool isGameplayActive = false;
		bool isGhost = false;
		bool hasRegisteredTargetVessel = false;
		bool hasNearbyPossessTarget = false;
		bool nearbyPossessIsRegistered = false;
		DirectX::SimpleMath::Vector3 nearbyPossessWorldPos = DirectX::SimpleMath::Vector3::Zero;
		bool hasLockedTarget = false;
		DirectX::SimpleMath::Vector3 lockedTargetWorldPos = DirectX::SimpleMath::Vector3::Zero;
		bool isStaminaLocked = false;
		bool isLockedOn = false;
		bool hasSpellChannel = false;
		bool isInCombat = false;
		bool isSlingshotActive = false;
		bool justCompletedSling = false;
		bool justPossessedOrAttuned = false;
		float lastSlingDistance = 0.0f;
		float activeHealthRatio = 1.0f;
		ActorID observedActorID = INVALID_ACTOR_ID;
	};

	// Renders a clean Unreal-style center dot over nearby possessable vessels (with a tutorial-only Q badge)
	// and minimalist, feathered non-blocking control whispers that retire once learned.
	class ContextualHintComponent : public IComponent, public IObserver
	{
	private:
		static constexpr float kRefWidth = 1280.0f;
		static constexpr float kRefHeight = 720.0f;

		std::vector<HintRule> m_rules;
		std::vector<float> m_ruleTimers;
		std::vector<DiscoveryCalloutRule> m_calloutRules;
		bool m_rulesLoadedFromData = false;
		bool m_calloutsLoadedFromData = false;
		HintObservationContext m_obs;
		ActorID m_registeredActorID = INVALID_ACTOR_ID;
		ActorID m_prevObservedActorID = INVALID_ACTOR_ID;
		float m_prevHealthRatio = 1.0f;
		bool m_prevWasGhost = false;
		int m_unblockedHitStreak = 0;
		bool m_needsSpacingHint = false;
		bool m_hasCompletedFirstPossess = false;
		float m_minStrategicSpacing = 25.0f;

		// Elden Ring-style target dots: blue for nearby possessable vessels, red for locked-on enemies/minions.
		float m_dotAlpha = 0.0f;
		float m_enemyDotAlpha = 0.0f;
		float m_dotPulseTime = 0.0f;
		float m_dotSizePx = 28.0f;
		DirectX::SimpleMath::Vector3 m_vesselDotOffset = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
		DirectX::SimpleMath::Vector3 m_enemyDotOffset = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
		std::string m_firstPossessLabel = "Press [Q]";
		DirectX::SimpleMath::Vector3 m_dotWorldPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 m_enemyDotWorldPos = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector4 m_dotTint = DirectX::SimpleMath::Vector4(0.22f, 0.72f, 1.0f, 1.0f);
		DirectX::SimpleMath::Vector4 m_enemyDotTint = DirectX::SimpleMath::Vector4(1.0f, 0.16f, 0.16f, 1.0f);

		int m_activeRuleIndex = -1;
		float m_activeDisplayTimer = 0.0f;
		float m_displayAlpha = 0.0f;
		float m_fadeSpeed = 6.5f;
		bool m_enabled = true;

		float m_anchorCenterX = 640.0f;
		float m_anchorY = 646.0f;
		bool m_isMovingObserved = false;
		float m_fontScale = 0.28f;
		std::string m_spriteFontPath = "Resources/Font/Cinzel-Bold.spritefont";
		std::string m_bodyFontPath = "Resources/Font/SegoeUI_18.spritefont";
		ID3D11Device* m_cachedDevice = nullptr;
		std::shared_ptr<DirectX::SpriteFont> m_font;
		std::shared_ptr<DirectX::SpriteFont> m_bodyFont;

		// Reactive Discovery Callout channel styled identically to the top-center Soulslike header.
		bool m_enableDiscoveryCallouts = true;
		std::string m_calloutTitle;
		std::string m_calloutDetail;
		DirectX::SimpleMath::Vector4 m_calloutAccent = DirectX::SimpleMath::Vector4(0.95f, 0.82f, 0.45f, 1.0f);
		float m_calloutTimer = 0.0f;
		float m_calloutDuration = 2.6f;
		float m_calloutAlpha = 0.0f;
		float m_calloutAnchorY = 568.0f;

		bool IsRuleConditionMet(const HintRule& rule) const;
		void MarkRulesByTrigger(HintTriggerKind kind);
		void SyncMessengerRegistration(ActorID targetActorID);
		void DrawEldenRingDot(
			GameContext& gameContext,
			DirectX::SpriteBatch* spriteBatch,
			ID3D11Device* device,
			const D3D11_VIEWPORT& vp,
			float scaleX,
			float scaleY,
			const DirectX::SimpleMath::Vector3& worldPos,
			const DirectX::SimpleMath::Vector4& glowTint,
			float alpha,
			bool drawTutorialKeyQ
		);

	public:
		ContextualHintComponent(Actor* owner);
		~ContextualHintComponent() override;

		std::string GetComponentName() const override { return "ContextualHintComponent"; }
		bool Is2D() const override { return true; }

		void Start() override;
		void Update(float deltaTime) override;
		void Draw(
			GameContext& /*gameContext*/,
			const DirectX::SimpleMath::Matrix& /*world*/,
			const DirectX::SimpleMath::Matrix& /*view*/,
			const DirectX::SimpleMath::Matrix& /*proj*/
		) override {}
		void Draw2D(GameContext& gameContext) override;

		void OnMessageAccepted(Message::MessageID messageID) override;
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

		void UpdateObservation(const HintObservationContext& ctx);
		void ApplyDefaultDualHintRules();
		void ApplyDefaultDiscoveryCallouts();
		void ResetProgress();
		void TriggerDiscoveryCallout(
			const std::string& title,
			const std::string& detail,
			const DirectX::SimpleMath::Vector4& accent,
			float duration = 2.6f
		);

		void SetEnabled(bool enabled) noexcept { m_enabled = enabled; }
		bool IsEnabled() const noexcept { return m_enabled; }
		void SetDiscoveryCalloutsEnabled(bool enabled) noexcept { m_enableDiscoveryCallouts = enabled; }
		bool AreDiscoveryCalloutsEnabled() const noexcept { return m_enableDiscoveryCallouts; }
		const std::vector<DiscoveryCalloutRule>& GetDiscoveryCalloutRules() const noexcept { return m_calloutRules; }
		std::vector<DiscoveryCalloutRule>& GetDiscoveryCalloutRules() noexcept { return m_calloutRules; }
		float GetMinStrategicSpacing() const noexcept { return m_minStrategicSpacing; }
		void SetMinStrategicSpacing(float spacing) noexcept { m_minStrategicSpacing = spacing; }
	};
}
