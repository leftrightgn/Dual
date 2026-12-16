//--------------------------------------------------------------------------------------
// File: SceneStateSwitcherComponent.cpp
// Author: HEIN SOE KHANT
//--------------------------------------------------------------------------------------
#include "pch.h"
#include "SceneStateSwitcherComponent.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/System/PostProcessSystem.h"
#include <algorithm>
#include <cstdio>

#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif

namespace HEIN
{
SceneStateSwitcherComponent::SceneStateSwitcherComponent(Actor* owner)
	: IComponent(owner)
{
	std::random_device rd;
	m_rng.seed(rd());
}

void SceneStateSwitcherComponent::SetIntervalRange(float minSeconds, float maxSeconds) noexcept
{
	m_minIntervalSeconds = std::max(0.25f, minSeconds);
	m_maxIntervalSeconds = std::max(m_minIntervalSeconds, maxSeconds);
}

float SceneStateSwitcherComponent::RollNextInterval()
{
	const float safeMin = std::max(0.25f, m_minIntervalSeconds);
	const float safeMax = std::max(safeMin, m_maxIntervalSeconds);
	if (!m_useRandomInterval || (safeMax - safeMin) <= 0.001f)
	{
		return safeMin;
	}
	std::uniform_real_distribution<float> dist(safeMin, safeMax);
	return dist(m_rng);
}

void SceneStateSwitcherComponent::Start()
{
	m_elapsedTimer = 0.0f;
	m_currentInterval = RollNextInterval();
	if (!m_slots.empty())
	{
		m_activeIndex = std::clamp(m_initialStateIndex, 0, static_cast<int>(m_slots.size()) - 1);
		ApplyActiveSlotToActors();
		m_hasAppliedInitial = true;
	}
}

void SceneStateSwitcherComponent::InitializeAfterDeserialize(GameContext& gameContext)
{
	m_gameContext = &gameContext;
}

void SceneStateSwitcherComponent::RemapActorReferences(const ActorRemapTable& remap)
{
	for (SceneStateSlot& slot : m_slots)
	{
		for (std::wstring& tag : slot.actorTags)
		{
			if (remap.HasTag(tag))
			{
				tag = remap.RemapTag(tag);
			}
		}
	}
}

void SceneStateSwitcherComponent::ApplyActiveSlotToActors()
{
	if (!m_owner || m_slots.empty()) return;
	ActorManager* manager = m_owner->GetActorManager();
	if (!manager) return;

	const int clampedIndex = std::clamp(m_activeIndex, 0, static_cast<int>(m_slots.size()) - 1);
	m_activeIndex = clampedIndex;

	// First deactivate and hide all actors referenced by non-active slots so shared tags never fight.
	for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
	{
		if (i == m_activeIndex) continue;
		for (const std::wstring& tag : m_slots[i].actorTags)
		{
			if (tag.empty()) continue;
			if (Actor* target = manager->GetActorByName(tag))
			{
				target->SetActive(false);
				target->SetVisible(false);
			}
		}
	}

	// Then activate and show every actor belonging to the currently active slot.
	for (const std::wstring& tag : m_slots[m_activeIndex].actorTags)
	{
		if (tag.empty()) continue;
		if (Actor* target = manager->GetActorByName(tag))
		{
			target->SetActive(true);
			target->SetVisible(true);
		}
	}
}

void SceneStateSwitcherComponent::SetActiveState(int index, bool triggerPulse)
{
	if (m_slots.empty()) return;
	const int clampedIndex = std::clamp(index, 0, static_cast<int>(m_slots.size()) - 1);
	const bool changed = (clampedIndex != m_activeIndex) || !m_hasAppliedInitial;
	m_activeIndex = clampedIndex;
	m_elapsedTimer = 0.0f;
	m_currentInterval = RollNextInterval();
	ApplyActiveSlotToActors();
	m_hasAppliedInitial = true;

	if (changed && triggerPulse && m_triggerImpactPulseOnSwitch && m_gameContext != nullptr && m_gameContext->postProcessSystem != nullptr)
	{
		m_gameContext->postProcessSystem->TriggerGlobalImpactPulse(
			m_pulseChromaticPeak,
			m_pulseRadialBlurPeak,
			m_pulseExposurePeak,
			m_pulseDuration);
	}
}

void SceneStateSwitcherComponent::SwitchToNextState()
{
	const int count = static_cast<int>(m_slots.size());
	if (count <= 1) return;

	int nextIndex = (m_activeIndex + 1) % count;
	if (m_pickRandomNextSlot && count > 2)
	{
		std::uniform_int_distribution<int> dist(0, count - 2);
		int picked = dist(m_rng);
		nextIndex = (picked >= m_activeIndex) ? (picked + 1) : picked;
	}
	SetActiveState(nextIndex, true);
}

void SceneStateSwitcherComponent::Update(float deltaTime)
{
	if (m_slots.empty()) return;

	// Ensure initial actor visibility/active state is enforced even if deserialized after other actors.
	if (!m_hasAppliedInitial)
	{
		m_activeIndex = std::clamp(m_initialStateIndex, 0, static_cast<int>(m_slots.size()) - 1);
		m_currentInterval = RollNextInterval();
		ApplyActiveSlotToActors();
		m_hasAppliedInitial = true;
	}

	if (!m_autoCycle || m_slots.size() <= 1) return;
	if (!m_simulationActive && !m_runInEditor) return;

	m_elapsedTimer += std::max(0.0f, deltaTime);
	if (m_elapsedTimer >= m_currentInterval)
	{
		SwitchToNextState();
	}
}

nlohmann::json SceneStateSwitcherComponent::Serialize()
{
	nlohmann::json data;
	data["InitialStateIndex"] = m_initialStateIndex;
	data["AutoCycle"] = m_autoCycle;
	data["UseRandomInterval"] = m_useRandomInterval;
	data["PickRandomNextSlot"] = m_pickRandomNextSlot;
	data["RunInEditor"] = m_runInEditor;
	data["MinIntervalSeconds"] = m_minIntervalSeconds;
	data["MaxIntervalSeconds"] = m_maxIntervalSeconds;
	data["TriggerImpactPulseOnSwitch"] = m_triggerImpactPulseOnSwitch;
	data["PulseChromaticPeak"] = m_pulseChromaticPeak;
	data["PulseRadialBlurPeak"] = m_pulseRadialBlurPeak;
	data["PulseExposurePeak"] = m_pulseExposurePeak;
	data["PulseDuration"] = m_pulseDuration;

	nlohmann::json slotsArr = nlohmann::json::array();
	for (const SceneStateSlot& slot : m_slots)
	{
		nlohmann::json slotJson;
		slotJson["Label"] = slot.label;
		nlohmann::json tagsArr = nlohmann::json::array();
		for (const std::wstring& tag : slot.actorTags)
		{
			tagsArr.push_back(StringUtils::ToString(tag));
		}
		slotJson["ActorTags"] = tagsArr;
		slotsArr.push_back(slotJson);
	}
	data["Slots"] = slotsArr;
	return data;
}

void SceneStateSwitcherComponent::Deserialize(const nlohmann::json& data)
{
	if (data.contains("InitialStateIndex")) m_initialStateIndex = data["InitialStateIndex"].get<int>();
	if (data.contains("AutoCycle")) m_autoCycle = data["AutoCycle"].get<bool>();
	if (data.contains("UseRandomInterval")) m_useRandomInterval = data["UseRandomInterval"].get<bool>();
	if (data.contains("PickRandomNextSlot")) m_pickRandomNextSlot = data["PickRandomNextSlot"].get<bool>();
	if (data.contains("RunInEditor")) m_runInEditor = data["RunInEditor"].get<bool>();
	if (data.contains("MinIntervalSeconds")) m_minIntervalSeconds = data["MinIntervalSeconds"].get<float>();
	if (data.contains("MaxIntervalSeconds")) m_maxIntervalSeconds = data["MaxIntervalSeconds"].get<float>();
	if (data.contains("TriggerImpactPulseOnSwitch")) m_triggerImpactPulseOnSwitch = data["TriggerImpactPulseOnSwitch"].get<bool>();
	if (data.contains("PulseChromaticPeak")) m_pulseChromaticPeak = data["PulseChromaticPeak"].get<float>();
	if (data.contains("PulseRadialBlurPeak")) m_pulseRadialBlurPeak = data["PulseRadialBlurPeak"].get<float>();
	if (data.contains("PulseExposurePeak")) m_pulseExposurePeak = data["PulseExposurePeak"].get<float>();
	if (data.contains("PulseDuration")) m_pulseDuration = data["PulseDuration"].get<float>();

	SetIntervalRange(m_minIntervalSeconds, m_maxIntervalSeconds);

	m_slots.clear();
	if (data.contains("Slots") && data["Slots"].is_array())
	{
		for (const auto& slotJson : data["Slots"])
		{
			SceneStateSlot slot;
			if (slotJson.contains("Label"))
			{
				slot.label = slotJson["Label"].get<std::string>();
			}
			if (slotJson.contains("ActorTags") && slotJson["ActorTags"].is_array())
			{
				for (const auto& tagVal : slotJson["ActorTags"])
				{
					slot.actorTags.push_back(StringUtils::ToWString(tagVal.get<std::string>()));
				}
			}
			m_slots.push_back(std::move(slot));
		}
	}

	m_hasAppliedInitial = false;
	m_activeIndex = m_slots.empty() ? 0 : std::clamp(m_initialStateIndex, 0, static_cast<int>(m_slots.size()) - 1);
	m_currentInterval = RollNextInterval();
}

void SceneStateSwitcherComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
#if HEIN_WITH_EDITOR
	if (ImGui::CollapsingHeader("SceneStateSwitcherComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::Checkbox("Auto-Cycle States", &m_autoCycle);
		ImGui::Checkbox("Use Random Interval", &m_useRandomInterval);
		if (m_useRandomInterval)
		{
			if (ImGui::SliderFloat("Min Interval (s)", &m_minIntervalSeconds, 0.5f, 30.0f, "%.1f s"))
			{
				SetIntervalRange(m_minIntervalSeconds, m_maxIntervalSeconds);
			}
			if (ImGui::SliderFloat("Max Interval (s)", &m_maxIntervalSeconds, 0.5f, 60.0f, "%.1f s"))
			{
				SetIntervalRange(m_minIntervalSeconds, m_maxIntervalSeconds);
			}
		}
		else
		{
			if (ImGui::SliderFloat("Switch Interval (s)", &m_minIntervalSeconds, 0.5f, 30.0f, "%.1f s"))
			{
				SetIntervalRange(m_minIntervalSeconds, m_minIntervalSeconds);
			}
		}

		if (m_slots.size() > 2)
		{
			ImGui::Checkbox("Pick Random Next Slot", &m_pickRandomNextSlot);
		}
		ImGui::Checkbox("Preview Auto-Cycle In Editor", &m_runInEditor);

		ImGui::Checkbox("Trigger Impact Pulse On Switch", &m_triggerImpactPulseOnSwitch);
		if (m_triggerImpactPulseOnSwitch)
		{
			ImGui::SliderFloat("Pulse Chromatic", &m_pulseChromaticPeak, 0.0f, 0.05f, "%.4f");
			ImGui::SliderFloat("Pulse Radial Blur", &m_pulseRadialBlurPeak, 0.0f, 0.15f, "%.3f");
			ImGui::SliderFloat("Pulse Exposure", &m_pulseExposurePeak, -0.5f, 1.0f, "%+.2f");
			ImGui::SliderFloat("Pulse Duration", &m_pulseDuration, 0.05f, 1.5f, "%.2f s");
		}

		if (!m_slots.empty())
		{
			const int maxIdx = static_cast<int>(m_slots.size()) - 1;
			ImGui::SliderInt("Initial State Index", &m_initialStateIndex, 0, maxIdx);
			ImGui::Text("Active State: %s (Next in %.1fs)",
				m_slots[std::clamp(m_activeIndex, 0, maxIdx)].label.c_str(),
				std::max(0.0f, m_currentInterval - m_elapsedTimer));

			if (ImGui::Button("Switch Now", ImVec2(-1.0f, 24.0f)))
			{
				SwitchToNextState();
			}
		}

		ImGui::Separator();
		int slotToRemove = -1;
		for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
		{
			ImGui::PushID(i);
			SceneStateSlot& slot = m_slots[i];
			const bool isActive = (i == m_activeIndex);
			char headerBuf[128];
			std::snprintf(headerBuf, sizeof(headerBuf), "%s%s###SlotHeader",
				slot.label.c_str(),
				isActive ? " [ACTIVE]" : "");

			if (ImGui::TreeNodeEx(headerBuf, ImGuiTreeNodeFlags_DefaultOpen))
			{
				char labelBuf[128];
				std::snprintf(labelBuf, sizeof(labelBuf), "%s", slot.label.c_str());
				if (ImGui::InputText("Label", labelBuf, sizeof(labelBuf)))
				{
					slot.label = labelBuf;
				}

				if (ImGui::Button("Activate Slot"))
				{
					SetActiveState(i, false);
				}
				ImGui::SameLine();
				if (ImGui::Button("Remove Slot"))
				{
					slotToRemove = i;
				}

				int tagToRemove = -1;
				for (int t = 0; t < static_cast<int>(slot.actorTags.size()); ++t)
				{
					ImGui::PushID(t);
					std::string tagUtf8 = StringUtils::ToString(slot.actorTags[t]);
					char tagBuf[128];
					std::snprintf(tagBuf, sizeof(tagBuf), "%s", tagUtf8.c_str());
					ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 32.0f);
					if (ImGui::InputText("##ActorTag", tagBuf, sizeof(tagBuf)))
					{
						slot.actorTags[t] = StringUtils::ToWString(tagBuf);
					}
					ImGui::SameLine();
					if (ImGui::Button("X"))
					{
						tagToRemove = t;
					}
					ImGui::PopID();
				}
				if (tagToRemove >= 0)
				{
					slot.actorTags.erase(slot.actorTags.begin() + tagToRemove);
				}
				if (ImGui::Button("+ Add Actor Tag"))
				{
					slot.actorTags.push_back(L"");
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}

		if (slotToRemove >= 0)
		{
			m_slots.erase(m_slots.begin() + slotToRemove);
			if (!m_slots.empty())
			{
				m_activeIndex = std::clamp(m_activeIndex, 0, static_cast<int>(m_slots.size()) - 1);
				m_initialStateIndex = std::clamp(m_initialStateIndex, 0, static_cast<int>(m_slots.size()) - 1);
			}
			else
			{
				m_activeIndex = 0;
				m_initialStateIndex = 0;
			}
		}

		if (ImGui::Button("+ Add State Slot", ImVec2(-1.0f, 24.0f)))
		{
			SceneStateSlot newSlot;
			newSlot.label = "State_" + std::to_string(m_slots.size());
			m_slots.push_back(std::move(newSlot));
		}
	}
#endif
}
}
