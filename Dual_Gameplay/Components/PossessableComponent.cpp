#include "pch.h"
#include "PossessableComponent.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#include <cstdio>
#endif

namespace HEIN
{
HEIN::PossessableComponent::PossessableComponent(Actor* owner)
	: HEIN::IComponent(owner)
{
}

HEIN::PossessableComponent::~PossessableComponent()
{
	if (m_owner && !m_owner->IsDestroying())
	{
		if (auto* faction = m_owner->GetComponent<FactionComponent>())
		{
			faction->RemoveTargetLock(this);
		}
	}
}

void HEIN::PossessableComponent::ApplyDormantAnimation(float blendDuration) const
{
	if (!m_owner) return;
	auto* animator = m_owner->GetComponent<AnimatorComponent>();
	if (!animator) return;

	// Stop locomotion blending and upper-body overlays so the dormant pose stays locked in place.
	animator->SetLocomotionDriven(false);
	animator->ClearOverlayAnimation(0.0f);

	std::string targetClip;
	if (!m_dormantAnimation.empty() && animator->HasAnimation(m_dormantAnimation))
	{
		targetClip = m_dormantAnimation;
	}
	else if (animator->HasAnimation("Idle"))
	{
		targetClip = "Idle";
	}

	if (targetClip.empty()) return;

	if (blendDuration > 0.0f)
	{
		animator->CrossfadeAnimation(targetClip, blendDuration, true);
	}
	else
	{
		animator->ChangeAnimation(targetClip);
	}
}

nlohmann::json HEIN::PossessableComponent::Serialize()
{
	nlohmann::json data = IComponent::Serialize();
	data["Radius"] = m_possessRadius;
	data["IsOccupied"] = m_isOccupied;
	data["StartRegistered"] = m_startRegistered;
	data["SwapSurgeDuration"] = m_swapSurgeDuration;
	data["SwapSurgeDamageMultiplier"] = m_swapSurgeDamageMultiplier;
	data["NearMissSurgeDamageMultiplier"] = m_nearMissSurgeDamageMultiplier;
	data["SwapSurgeStaminaMultiplier"] = m_swapSurgeStaminaMultiplier;
	data["SlingshotRange"] = m_slingshotRange;
	data["SwapCooldown"] = m_swapCooldown;
	data["CancelAimCooldown"] = m_cancelAimCooldown;
	data["TetherOffset"] = { m_tetherOffset.x, m_tetherOffset.y, m_tetherOffset.z };
	data["TetherArcLift"] = m_tetherArcLift;
	data["DormantAnimation"] = m_dormantAnimation;
	return data;
}

void HEIN::PossessableComponent::Deserialize(const nlohmann::json& data)
{
	IComponent::Deserialize(data);
	if (data.contains("Radius")) m_possessRadius = data["Radius"];
	if (data.contains("IsOccupied")) m_isOccupied = data["IsOccupied"];
	if (data.contains("StartRegistered")) m_startRegistered = data["StartRegistered"];
	m_isRegistered = m_startRegistered;
	if (data.contains("SwapSurgeDuration")) m_swapSurgeDuration = data["SwapSurgeDuration"];
	if (data.contains("SwapSurgeDamageMultiplier")) m_swapSurgeDamageMultiplier = data["SwapSurgeDamageMultiplier"];
	if (data.contains("NearMissSurgeDamageMultiplier")) m_nearMissSurgeDamageMultiplier = data["NearMissSurgeDamageMultiplier"];
	if (data.contains("SwapSurgeStaminaMultiplier")) m_swapSurgeStaminaMultiplier = data["SwapSurgeStaminaMultiplier"];
	if (data.contains("SlingshotRange")) m_slingshotRange = data["SlingshotRange"];
	if (data.contains("SwapCooldown")) m_swapCooldown = data["SwapCooldown"];
	if (data.contains("CancelAimCooldown")) m_cancelAimCooldown = data["CancelAimCooldown"];
	if (data.contains("TetherOffset") && data["TetherOffset"].is_array() && data["TetherOffset"].size() >= 3)
	{
		m_tetherOffset = DirectX::SimpleMath::Vector3(
			data["TetherOffset"][0].get<float>(),
			data["TetherOffset"][1].get<float>(),
			data["TetherOffset"][2].get<float>()
		);
	}
	if (data.contains("TetherArcLift")) m_tetherArcLift = data["TetherArcLift"];
	if (data.contains("DormantAnimation") && data["DormantAnimation"].is_string())
	{
		m_dormantAnimation = data["DormantAnimation"].get<std::string>();
	}
}

#if HEIN_WITH_EDITOR
void HEIN::PossessableComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
	if (ImGui::CollapsingHeader("PossessableComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::DragFloat("Possess Radius", &m_possessRadius, 0.5f, 1.0f, 100.0f);
		ImGui::Checkbox("Is Occupied", &m_isOccupied);
		ImGui::Checkbox("Start Registered", &m_startRegistered);
		ImGui::Text("Runtime Registered: %s", m_isRegistered ? "Yes" : "No");
		ImGui::DragFloat("Swap Surge Duration (s)", &m_swapSurgeDuration, 0.1f, 0.0f, 15.0f);
		ImGui::DragFloat("Swap Surge Damage Mult", &m_swapSurgeDamageMultiplier, 0.05f, 1.0f, 3.0f);
		ImGui::DragFloat("Near-Miss Surge Damage Mult", &m_nearMissSurgeDamageMultiplier, 0.05f, 1.0f, 4.0f);
		ImGui::DragFloat("Swap Surge Posture Mult", &m_swapSurgeStaminaMultiplier, 0.05f, 1.0f, 3.0f);
		ImGui::DragFloat("Slingshot Range (0 = Unlimited)", &m_slingshotRange, 1.0f, 0.0f, 1000.0f);
		ImGui::DragFloat("Swap Cooldown (s)", &m_swapCooldown, 0.05f, 0.0f, 30.0f);
		ImGui::DragFloat("Cancel Aim Cooldown (s)", &m_cancelAimCooldown, 0.05f, 0.0f, 15.0f);
		ImGui::DragFloat3("Tether Anchor Offset", &m_tetherOffset.x, 0.25f, -50.0f, 50.0f, "%.1f");
		ImGui::DragFloat("Tether Arc Lift", &m_tetherArcLift, 0.2f, 0.0f, 30.0f, "%.1f");

		auto* animator = m_owner ? m_owner->GetComponent<AnimatorComponent>() : nullptr;
		if (animator)
		{
			const std::vector<std::string> clipNames = animator->GetClipNames();
			const char* previewLabel = m_dormantAnimation.empty() ? "(None)" : m_dormantAnimation.c_str();
			if (ImGui::BeginCombo("Dormant Animation", previewLabel))
			{
				for (const std::string& clipName : clipNames)
				{
					const bool isSelected = (m_dormantAnimation == clipName);
					if (ImGui::Selectable(clipName.c_str(), isSelected))
					{
						m_dormantAnimation = clipName;
						if (!m_isOccupied)
						{
							ApplyDormantAnimation(0.0f);
						}
					}
					if (isSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}

			if (ImGui::Button("Preview Dormant Animation"))
			{
				ApplyDormantAnimation(0.0f);
			}
		}
		else
		{
			char animBuf[128] = {};
			std::snprintf(animBuf, sizeof(animBuf), "%s", m_dormantAnimation.c_str());
			if (ImGui::InputText("Dormant Animation", animBuf, sizeof(animBuf)))
			{
				m_dormantAnimation = animBuf;
			}
		}
	}
}
#else
void HEIN::PossessableComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
} // namespace HEIN
