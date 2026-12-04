#pragma once
#include "../../External/Engine/Components/SoundComponent.h"
#include <string>

namespace HEIN
{
	/**
	 * @enum CombatImpactSoundType
	 * @brief Game-domain combat collision audio categories mapped onto generic SoundComponent event keys.
	 */
	enum class CombatImpactSoundType : int
	{
		ParryClash = 0,
		BlockGuard = 1,
		GuardBreak = 2,
		FleshHit = 3,
		HeavyHit = 4
	};

	/**
	 * @brief Registers DUAL sound presets that load data-driven .soundbank.json assets instead of hardcoding .wav paths in C++.
	 */
	inline void RegisterDualAudioPresets()
	{
		static bool s_registered = false;
		if (s_registered) return;
		s_registered = true;

		SoundComponent::RegisterPreset("BGM", [](SoundComponent& comp)
		{
			comp.LoadSoundBank("Resources/Data/Audio/BGM_Default.soundbank.json", false);
		});

		SoundComponent::RegisterPreset("CombatCharacter", [](SoundComponent& comp)
		{
			comp.LoadSoundBank("Resources/Data/Audio/CombatCharacter.soundbank.json", false);
		});

		SoundComponent::RegisterPreset("UIButton", [](SoundComponent& comp)
		{
			comp.LoadSoundBank("Resources/Data/Audio/UIButton.soundbank.json", false);
		});
	}

	/**
	 * @brief Dispatches combat impact sounds purely by logical event key so gameplay C++ owns zero audio file paths.
	 */
	inline void PlayCombatImpactSound(SoundComponent& soundComp, CombatImpactSoundType impactType, float intensityMultiplier = 1.0f)
	{
		// Auto-bind default CombatCharacter SoundBank once if a legacy actor has no cues configured yet.
		if (soundComp.GetCues().empty())
		{
			soundComp.LoadSoundBank("Resources/Data/Audio/CombatCharacter.soundbank.json", false);
		}

		switch (impactType)
		{
		case CombatImpactSoundType::ParryClash:
			soundComp.PlayEvent("ParryClash", intensityMultiplier);
			break;
		case CombatImpactSoundType::BlockGuard:
			soundComp.PlayEvent("BlockGuard", intensityMultiplier);
			break;
		case CombatImpactSoundType::GuardBreak:
			soundComp.PlayEvent("GuardBreak", intensityMultiplier);
			break;
		case CombatImpactSoundType::FleshHit:
			soundComp.PlayEvent("FleshHit", intensityMultiplier);
			break;
		case CombatImpactSoundType::HeavyHit:
			if (!soundComp.PlayEvent("HeavyHit", intensityMultiplier * 1.15f))
			{
				soundComp.PlayEvent("FleshHit", intensityMultiplier * 1.15f);
			}
			break;
		}
	}
}
