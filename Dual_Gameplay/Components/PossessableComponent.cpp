#include "pch.h"
#include "PossessableComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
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

nlohmann::json HEIN::PossessableComponent::Serialize()
{
	nlohmann::json data = IComponent::Serialize();
	data["Radius"] = m_possessRadius;
	data["IsOccupied"] = m_isOccupied;
	return data;
}

void HEIN::PossessableComponent::Deserialize(const nlohmann::json& data)
{
	IComponent::Deserialize(data);
	if (data.contains("Radius")) m_possessRadius = data["Radius"];
	if (data.contains("IsOccupied")) m_isOccupied = data["IsOccupied"];
}

#if HEIN_WITH_EDITOR
void HEIN::PossessableComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
	if (ImGui::CollapsingHeader("PossessableComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::DragFloat("Possess Radius", &m_possessRadius, 0.5f, 1.0f, 100.0f);
		ImGui::Checkbox("Is Occupied", &m_isOccupied);
	}
}
#else
void HEIN::PossessableComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
} // namespace HEIN
