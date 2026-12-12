#pragma once
#include "SimpleMath.h"
#include "SpriteBatch.h"
#include "SpriteFont.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <memory>
#include <string>

namespace HEIN
{
	// Generic proximity scene-transition portal usable on any gate, doorway, or waypoint actor.
	class ScenePortalComponent : public IComponent
	{
	private:
		static constexpr float kRefWidth = 1280.0f;
		static constexpr float kRefHeight = 720.0f;

		std::string m_targetSceneName = "GameScene";
		std::string m_portalLabel = "ENTER ARENA";
		std::string m_spriteFontPath = "Resources/Font/Cinzel-Bold.spritefont";
		float m_triggerRadius = 26.0f;
		float m_promptRadius = 110.0f;
		bool m_markTutorialCompleted = false;
		bool m_enabled = true;
		bool m_hasTriggered = false;
		float m_labelAlpha = 0.0f;
		float m_pulseTime = 0.0f;
		DirectX::SimpleMath::Vector3 m_labelWorldOffset = DirectX::SimpleMath::Vector3(0.0f, 22.0f, 0.0f);
		DirectX::SimpleMath::Vector4 m_labelTint = DirectX::SimpleMath::Vector4(0.96f, 0.88f, 0.64f, 1.0f);
		ID3D11Device* m_cachedDevice = nullptr;
		std::shared_ptr<DirectX::SpriteFont> m_font;

	public:
		ScenePortalComponent(Actor* owner);
		~ScenePortalComponent() override = default;

		std::string GetComponentName() const override { return "ScenePortalComponent"; }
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

		// Evaluates horizontal distance from the active player actor and loads the destination scene on entry.
		void UpdatePortalProximity(GameContext& gameContext, Actor* playerActor, bool isPlaying);

		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

		const std::string& GetTargetSceneName() const noexcept { return m_targetSceneName; }
		void SetTargetSceneName(const std::string& name) { m_targetSceneName = name; }
		const std::string& GetPortalLabel() const noexcept { return m_portalLabel; }
		void SetPortalLabel(const std::string& label) { m_portalLabel = label; }
		float GetTriggerRadius() const noexcept { return m_triggerRadius; }
		void SetTriggerRadius(float radius) noexcept { m_triggerRadius = radius; }
		bool GetMarkTutorialCompleted() const noexcept { return m_markTutorialCompleted; }
		void SetMarkTutorialCompleted(bool mark) noexcept { m_markTutorialCompleted = mark; }
		void ResetTrigger() noexcept { m_hasTriggered = false; }
	};
}
