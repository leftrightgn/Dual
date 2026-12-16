//--------------------------------------------------------------------------------------
// File: SceneStateSwitcherComponent.h
// Author: HEIN SOE KHANT
//--------------------------------------------------------------------------------------
#pragma once
#include "../../External/Engine/Components/IComponent.h"
#include <random>
#include <string>
#include <vector>

struct GameContext;

namespace HEIN
{
struct SceneStateSlot
{
	std::string label = "State";
	std::vector<std::wstring> actorTags;
};

/**
 * @class SceneStateSwitcherComponent
 * @brief Generic data-driven switcher that toggles actor groups active/visible on a fixed or random timer.
 *
 * Attachable to any Actor in any scene. Activating a state slot enables and shows all actors in that
 * slot while deactivating and hiding all actors in every other slot. Any actor carrying an actor-bound
 * PostProcessVolumeComponent automatically overrides or yields the scene's global post-processing.
 */
class SceneStateSwitcherComponent : public IComponent
{
public:
	SceneStateSwitcherComponent(Actor* owner);
	~SceneStateSwitcherComponent() override = default;

	std::string GetComponentName() const override { return "SceneStateSwitcherComponent"; }
	void Start() override;
	void Update(float deltaTime) override;
	void InitializeAfterDeserialize(GameContext& gameContext) override;
	void RemapActorReferences(const ActorRemapTable& remap) override;
	nlohmann::json Serialize() override;
	void Deserialize(const nlohmann::json& data) override;
	void OnInspectorGUI(GameContext& gameContext) override;

	void SetActiveState(int index, bool triggerPulse = true);
	void SwitchToNextState();
	void SetSimulationActive(bool active) noexcept { m_simulationActive = active; }

	int GetActiveStateIndex() const noexcept { return m_activeIndex; }
	int GetSlotCount() const noexcept { return static_cast<int>(m_slots.size()); }
	std::vector<SceneStateSlot>& GetSlots() noexcept { return m_slots; }
	const std::vector<SceneStateSlot>& GetSlots() const noexcept { return m_slots; }

	void SetAutoCycle(bool enabled) noexcept { m_autoCycle = enabled; }
	void SetUseRandomInterval(bool enabled) noexcept { m_useRandomInterval = enabled; }
	void SetIntervalRange(float minSeconds, float maxSeconds) noexcept;
	void SetRunInEditor(bool enabled) noexcept { m_runInEditor = enabled; }

private:
	void ApplyActiveSlotToActors();
	float RollNextInterval();

	std::vector<SceneStateSlot> m_slots;
	int m_initialStateIndex = 0;
	int m_activeIndex = 0;
	bool m_autoCycle = true;
	bool m_useRandomInterval = true;
	bool m_pickRandomNextSlot = false;
	bool m_runInEditor = false;
	float m_minIntervalSeconds = 4.0f;
	float m_maxIntervalSeconds = 9.0f;
	float m_elapsedTimer = 0.0f;
	float m_currentInterval = 5.0f;
	bool m_triggerImpactPulseOnSwitch = false;
	float m_pulseChromaticPeak = 0.014f;
	float m_pulseRadialBlurPeak = 0.04f;
	float m_pulseExposurePeak = 0.20f;
	float m_pulseDuration = 0.28f;
	bool m_simulationActive = true;
	bool m_hasAppliedInitial = false;
	GameContext* m_gameContext = nullptr;
	std::mt19937 m_rng;
};
}
