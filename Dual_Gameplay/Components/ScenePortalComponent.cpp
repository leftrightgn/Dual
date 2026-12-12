#include "pch.h"
#include "ScenePortalComponent.h"
#include "Common/PlayerProfile.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/Scene/SceneManager.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace HEIN
{
	ScenePortalComponent::ScenePortalComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	void ScenePortalComponent::Start()
	{
		m_hasTriggered = false;
		m_labelAlpha = 0.0f;
	}

	void ScenePortalComponent::Update(float deltaTime)
	{
		const float safeDt = (deltaTime > 0.0f && deltaTime < 0.25f) ? deltaTime : 0.016f;
		m_pulseTime += safeDt;
	}

	void ScenePortalComponent::UpdatePortalProximity(GameContext& gameContext, Actor* playerActor, bool isPlaying)
	{
		if (!m_enabled || !m_owner || !playerActor || !isPlaying || m_hasTriggered)
		{
			m_labelAlpha = std::max(0.0f, m_labelAlpha - 0.08f);
			return;
		}
		const auto* portalTrans = m_owner->GetComponent<TransformComponent>();
		const auto* playerTrans = playerActor->GetComponent<TransformComponent>();
		if (!portalTrans || !playerTrans) return;

		// Use planar XZ distance so elevated archways or small vertical steps trigger reliably.
		const DirectX::SimpleMath::Vector3 delta = playerTrans->GetPosition() - portalTrans->GetPosition();
		const float planarDist = std::sqrt(delta.x * delta.x + delta.z * delta.z);

		const float targetAlpha = (planarDist <= m_promptRadius) ? 1.0f : 0.0f;
		m_labelAlpha += (targetAlpha - m_labelAlpha) * 0.14f;

		if (planarDist <= m_triggerRadius && !m_targetSceneName.empty() && gameContext.sceneManager)
		{
			m_hasTriggered = true;
			if (m_markTutorialCompleted)
			{
				PlayerProfile::SetTutorialCompleted(true);
			}
			gameContext.sceneManager->LoadScene(m_targetSceneName);
		}
	}

	void ScenePortalComponent::Draw2D(GameContext& gameContext)
	{
		if (!m_enabled || !m_owner || m_labelAlpha <= 0.01f || m_portalLabel.empty()) return;
		if (!gameContext.showUI || gameContext.isSceneViewPass || !gameContext.mainCamera) return;

		const auto* portalTrans = m_owner->GetComponent<TransformComponent>();
		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
		DirectX::SpriteBatch* spriteBatch = gameContext.spriteBatch;
		if (!portalTrans || !device || !context || !spriteBatch) return;

		if (m_cachedDevice != device)
		{
			m_cachedDevice = device;
			m_font.reset();
		}
		if (!m_font && !m_spriteFontPath.empty())
		{
			m_font = UIButtonComponent::GetOrCreateFont(device, StringUtils::ToWString(m_spriteFontPath));
		}
		if (!m_font) return;

		D3D11_VIEWPORT vp = gameContext.gameViewport;
		if (vp.Width <= 0.0f || vp.Height <= 0.0f)
		{
			vp = gameContext.deviceResources.GetScreenViewport();
		}

		// Project the portal archway anchor into 2D screen space to float the destination title above the gate.
		const DirectX::SimpleMath::Matrix view = gameContext.mainCamera->GetView();
		const float aspect = (vp.Height > 0.0f) ? (vp.Width / vp.Height) : (kRefWidth / kRefHeight);
		float fov = gameContext.mainCamera->GetFov();
		if (fov <= 0.0f) fov = DirectX::XM_PIDIV4;
		const DirectX::SimpleMath::Matrix proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fov, aspect, 0.1f, 5000.0f);

		const DirectX::SimpleMath::Vector3 worldPos = portalTrans->GetPosition() + m_labelWorldOffset;
		const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
			DirectX::XMLoadFloat3(&worldPos),
			vp.TopLeftX,
			vp.TopLeftY,
			vp.Width,
			vp.Height,
			0.0f,
			1.0f,
			proj,
			view,
			DirectX::XMMatrixIdentity()
		);
		DirectX::SimpleMath::Vector3 screenPt;
		DirectX::XMStoreFloat3(&screenPt, projected);
		if (screenPt.z < 0.0f || screenPt.z > 1.0f) return;

		const float scaleX = vp.Width / kRefWidth;
		const float scaleY = vp.Height / kRefHeight;
		const float textScale = std::min(scaleX, scaleY) * 0.42f;
		const float bobOffset = std::sin(m_pulseTime * 2.5f) * 3.0f * scaleY;
		const std::wstring wLabel = StringUtils::ToWString(m_portalLabel);
		const DirectX::SimpleMath::Vector2 textSize = DirectX::SimpleMath::Vector2(m_font->MeasureString(wLabel.c_str())) * textScale;
		const DirectX::SimpleMath::Vector2 pos(screenPt.x - textSize.x * 0.5f, screenPt.y - textSize.y * 0.5f + bobOffset);

		const DirectX::SimpleMath::Vector4 shadowCol(0.05f, 0.05f, 0.08f, 0.80f * m_labelAlpha);
		const DirectX::SimpleMath::Vector4 textCol(m_labelTint.x, m_labelTint.y, m_labelTint.z, m_labelTint.w * m_labelAlpha);

		spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());
		m_font->DrawString(spriteBatch, wLabel.c_str(), DirectX::SimpleMath::Vector2(pos.x + 1.5f, pos.y + 1.5f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
		m_font->DrawString(spriteBatch, wLabel.c_str(), pos, textCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
		spriteBatch->End();
	}

	nlohmann::json ScenePortalComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["TargetSceneName"] = m_targetSceneName;
		data["PortalLabel"] = m_portalLabel;
		data["SpriteFontPath"] = m_spriteFontPath;
		data["TriggerRadius"] = m_triggerRadius;
		data["PromptRadius"] = m_promptRadius;
		data["MarkTutorialCompleted"] = m_markTutorialCompleted;
		data["Enabled"] = m_enabled;
		data["LabelWorldOffset"] = { m_labelWorldOffset.x, m_labelWorldOffset.y, m_labelWorldOffset.z };
		data["LabelTint"] = { m_labelTint.x, m_labelTint.y, m_labelTint.z, m_labelTint.w };
		return data;
	}

	void ScenePortalComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		if (data.contains("TargetSceneName")) m_targetSceneName = data["TargetSceneName"].get<std::string>();
		if (data.contains("PortalLabel")) m_portalLabel = data["PortalLabel"].get<std::string>();
		if (data.contains("SpriteFontPath")) m_spriteFontPath = data["SpriteFontPath"].get<std::string>();
		if (data.contains("TriggerRadius")) m_triggerRadius = std::max(1.0f, data["TriggerRadius"].get<float>());
		if (data.contains("PromptRadius")) m_promptRadius = std::max(m_triggerRadius, data["PromptRadius"].get<float>());
		if (data.contains("MarkTutorialCompleted")) m_markTutorialCompleted = data["MarkTutorialCompleted"].get<bool>();
		if (data.contains("Enabled")) m_enabled = data["Enabled"].get<bool>();
		if (data.contains("LabelWorldOffset") && data["LabelWorldOffset"].is_array() && data["LabelWorldOffset"].size() == 3)
		{
			m_labelWorldOffset = DirectX::SimpleMath::Vector3(
				data["LabelWorldOffset"][0].get<float>(),
				data["LabelWorldOffset"][1].get<float>(),
				data["LabelWorldOffset"][2].get<float>()
			);
		}
		if (data.contains("LabelTint") && data["LabelTint"].is_array() && data["LabelTint"].size() == 4)
		{
			m_labelTint = DirectX::SimpleMath::Vector4(
				data["LabelTint"][0].get<float>(),
				data["LabelTint"][1].get<float>(),
				data["LabelTint"][2].get<float>(),
				data["LabelTint"][3].get<float>()
			);
		}
	}

#if HEIN_WITH_EDITOR
	void ScenePortalComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (ImGui::CollapsingHeader("ScenePortalComponent", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Enabled", &m_enabled);
			char targetBuf[128] = {};
			sprintf_s(targetBuf, "%s", m_targetSceneName.c_str());
			if (ImGui::InputText("Target Scene", targetBuf, sizeof(targetBuf)))
			{
				m_targetSceneName = targetBuf;
			}
			char labelBuf[128] = {};
			sprintf_s(labelBuf, "%s", m_portalLabel.c_str());
			if (ImGui::InputText("Portal Label", labelBuf, sizeof(labelBuf)))
			{
				m_portalLabel = labelBuf;
			}
			ImGui::DragFloat("Trigger Radius", &m_triggerRadius, 0.5f, 2.0f, 150.0f);
			ImGui::DragFloat("Prompt Radius", &m_promptRadius, 1.0f, m_triggerRadius, 300.0f);
			ImGui::Checkbox("Mark Tutorial Completed On Enter", &m_markTutorialCompleted);
			ImGui::DragFloat3("Label World Offset", &m_labelWorldOffset.x, 0.5f);
			ImGui::ColorEdit4("Label Tint", &m_labelTint.x);
		}
	}
#else
	void ScenePortalComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
