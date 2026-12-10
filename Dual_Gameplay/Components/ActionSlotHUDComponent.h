#pragma once
#include "SimpleMath.h"
#include "SpriteBatch.h"
#include "SpriteFont.h"
#include "../../External/Engine/Components/HudVisibility.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/DebugingTools/IGizmoEditable.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <wrl/client.h>

namespace HEIN
{
	struct LoadoutEntry;

	// Free-positioned HUD card bound to any EquipmentLoadoutComponent channel.
	struct SlotBoxConfig
	{
		std::string id;
		std::string channelKey = "Spells";
		bool showFixedIndex = false;
		int fixedIndex = 0;
		float posX = 88.0f;
		float posY = 480.0f;
		float width = 54.0f;
		float height = 64.0f;
		bool visible = true;
		bool hideWhenEmpty = false;
		std::string keyHint;
		std::string emptyIconStyle = "Empty";
		std::string bgTexPath;
		std::string frameTexPath;
		std::string selectedFrameTexPath;
	};

	// Game-layer action slot HUD supporting spell slot strips, single-card cycling,
	// procedural/custom crests, and per-slot ImGuizmo authoring.
	class ActionSlotHUDComponent : public IComponent, public IGizmoEditable
	{
	private:
		static constexpr float kRefWidth = 1280.0f;
		static constexpr float kRefHeight = 720.0f;

		std::vector<SlotBoxConfig> m_slots;
		bool m_isVisible = true;
		HudVisibilityMode m_visibilityMode = HudVisibilityMode::ActiveViewerOnly;
		bool m_showKeyHints = true;
		bool m_showActiveTitle = false;

		std::string m_spriteFontPath = "Resources/Font/Cinzel-Bold.spritefont";
		DirectX::SimpleMath::Vector4 m_bgColor = DirectX::SimpleMath::Vector4(0.05f, 0.05f, 0.07f, 0.88f);
		DirectX::SimpleMath::Vector4 m_borderColor = DirectX::SimpleMath::Vector4(0.42f, 0.36f, 0.24f, 0.82f);
		DirectX::SimpleMath::Vector4 m_highlightColor = DirectX::SimpleMath::Vector4(0.84f, 0.69f, 0.34f, 0.96f);
		DirectX::SimpleMath::Vector4 m_titleColor = DirectX::SimpleMath::Vector4(0.95f, 0.91f, 0.80f, 0.98f);
		DirectX::SimpleMath::Vector4 m_hintColor = DirectX::SimpleMath::Vector4(0.76f, 0.70f, 0.56f, 0.86f);
		float m_borderThickness = 2.0f;
		float m_slotPadding = 5.0f;
		float m_fontScale = 1.0f;

		int m_selectedSlotIndex = -1;

		ID3D11Device* m_cachedDevice = nullptr;
		std::shared_ptr<DirectX::SpriteFont> m_font;
		// Per-component resolved texture map avoids per-frame UTF-8->UTF-16 conversions and cache lookups in Draw2D.
		std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_resolvedTextures;

		ID3D11ShaderResourceView* ResolveTextureSRV(ID3D11Device* device, const std::string& path);
		bool ResolveDisplayEntry(const SlotBoxConfig& box, LoadoutEntry& outEntry, float& outAlertTimer) const;
		void DrawSlotCard(
			GameContext& gameContext,
			DirectX::SpriteBatch* spriteBatch,
			ID3D11Device* device,
			const SlotBoxConfig& box,
			int slotIdx,
			float scaleX,
			float scaleY,
			float vpX,
			float vpY
		);

	public:
		ActionSlotHUDComponent(Actor* owner);

		std::string GetComponentName() const override { return "ActionSlotHUDComponent"; }
		bool Is2D() const override { return true; }
		bool Is2DGizmo() const override { return true; }

		void Start() override;
		void Update(float /*deltaTime*/) override {}
		void Draw(
			GameContext& /*gameContext*/,
			const DirectX::SimpleMath::Matrix& /*world*/,
			const DirectX::SimpleMath::Matrix& /*view*/,
			const DirectX::SimpleMath::Matrix& /*proj*/
		) override {}
		void Draw2D(GameContext& gameContext) override;

		bool HitTest2D(float refX, float refY) override;
		void ClearSubSelection() override { m_selectedSlotIndex = -1; }
		void DrawGizmo(
			const DirectX::SimpleMath::Matrix& view,
			const DirectX::SimpleMath::Matrix& proj,
			int operation,
			int mode
		) override;

		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

		void ApplySingleSpellSlotPreset(const std::string& channelKey = "Spells");
		void ApplyHorizontalBarPreset(const std::string& channelKey = "Spells", int count = 4);
		void ApplyGrid2x2Preset(const std::string& channelKey = "Spells");

		void SetVisible(bool visible) noexcept { m_isVisible = visible; }
		bool IsVisible() const noexcept { return m_isVisible; }
		void SetVisibilityMode(HudVisibilityMode mode) noexcept { m_visibilityMode = mode; }
		const std::vector<SlotBoxConfig>& GetSlots() const noexcept { return m_slots; }
		std::vector<SlotBoxConfig>& GetSlotsMutable() noexcept { return m_slots; }
	};
}
