#pragma once
#include "../../External/Engine/Components/SoundComponent.h"
#include <algorithm>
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
	 * @brief Registers DUAL-specific sound presets onto SoundComponent's generic preset registry.
	 */
	inline void RegisterDualAudioPresets()
	{
		static bool s_registered = false;
		if (s_registered) return;
		s_registered = true;

		SoundComponent::RegisterPreset("BGM", [](SoundComponent& comp)
		{
			auto addBgm = [&](const char* name, const char* path, bool loop, bool onStart, float fade)
			{
				SoundCueEntry e;
				e.cueName = name;
				e.filePath = path;
				e.bus = AudioBus::BGM;
				e.volume = 0.85f;
				e.pitch = 0.0f;
				e.pitchVariance = 0.0f;
				e.isLooping = loop;
				e.playOnStart = onStart;
				e.crossfadeDuration = fade;
				comp.AddOrUpdateCue(e);
			};

			addBgm("BGM_Arena", "Resources/Audio/BGM_Arena.wav", true, false, 1.5f);
			addBgm("BGM_Intro", "Resources/Audio/BGM_Intro.wav", true, false, 1.2f);
			addBgm("BGM_Victory", "Resources/Audio/BGM_Victory.wav", false, false, 0.8f);
			addBgm("BGM_GameOver", "Resources/Audio/BGM_GameOver.wav", false, false, 0.8f);

			SoundCueEntry windAmbient;
			windAmbient.cueName = "Wind_Ambient";
			windAmbient.filePath = "Resources/Audio/Wind.wav";
			windAmbient.bus = AudioBus::Ambient;
			windAmbient.volume = 0.24f;
			windAmbient.pitch = 0.0f;
			windAmbient.pitchVariance = 0.0f;
			windAmbient.isLooping = true;
			windAmbient.playOnStart = true;
			windAmbient.crossfadeDuration = 1.5f;
			comp.AddOrUpdateCue(windAmbient);
		});

		SoundComponent::RegisterPreset("CombatCharacter", [](SoundComponent& comp)
		{
			auto addSfx = [&](const char* name, const char* path, float vol, float pitchVar, bool duck, float duckVol, float holdSec, float releaseSpd)
			{
				SoundCueEntry e;
				e.cueName = name;
				e.filePath = path;
				e.bus = AudioBus::CombatSFX;
				e.volume = vol;
				e.pitch = 0.0f;
				e.pitchVariance = pitchVar;
				e.isLooping = false;
				e.playOnStart = false;
				e.ducking.enabled = duck;
				e.ducking.targetBus = AudioBus::BGM;
				e.ducking.targetVolume = duckVol;
				e.ducking.attackSpeed = 28.0f;
				e.ducking.holdDuration = holdSec;
				e.ducking.releaseSpeed = releaseSpd;
				comp.AddOrUpdateCue(e);
			};

			addSfx("Slash1", "Resources/Audio/Slash_Swing.wav", 0.90f, 0.05f, false, 1.0f, 0.0f, 3.0f);
			addSfx("Slash2", "Resources/Audio/Slash_Swing.wav", 0.92f, 0.05f, false, 1.0f, 0.0f, 3.0f);
			addSfx("Slash3", "Resources/Audio/Slash_Heavy.wav", 1.00f, 0.04f, true, 0.55f, 0.15f, 3.5f);
			addSfx("HeavySlam", "Resources/Audio/Slash_Heavy.wav", 1.05f, 0.03f, true, 0.45f, 0.22f, 3.0f);
			addSfx("Dodge", "Resources/Audio/Dodge_Roll.wav", 0.80f, 0.04f, false, 1.0f, 0.0f, 3.0f);
			addSfx("Footstep", "Resources/Audio/Footstep.wav", 0.12f, 0.06f, false, 1.0f, 0.0f, 3.0f);
			addSfx("Clash_Parry", "Resources/Audio/Clash_Parry.wav", 1.10f, 0.04f, true, 0.25f, 0.35f, 2.8f);
			addSfx("Guard_Block", "Resources/Audio/Guard_Block.wav", 0.95f, 0.05f, true, 0.55f, 0.14f, 4.0f);
			addSfx("Guard_Break", "Resources/Audio/Guard_Break.wav", 1.10f, 0.03f, true, 0.22f, 0.45f, 2.4f);
			addSfx("Hit_Flesh", "Resources/Audio/Hit_Flesh.wav", 0.95f, 0.05f, false, 1.0f, 0.0f, 3.0f);

			comp.SetEventCue("ParryClash", "Clash_Parry");
			comp.SetEventCue("BlockGuard", "Guard_Block");
			comp.SetEventCue("GuardBreak", "Guard_Break");
			comp.SetEventCue("FleshHit", "Hit_Flesh");
			comp.SetEventCue("HeavyHit", "Hit_Flesh");
		});

		SoundComponent::RegisterPreset("UIButton", [](SoundComponent& comp)
		{
			SoundCueEntry hover;
			hover.cueName = "UI_Hover";
			hover.filePath = "Resources/Audio/UI_Hover.wav";
			hover.bus = AudioBus::UISFX;
			hover.volume = 0.75f;
			hover.pitchVariance = 0.02f;
			comp.AddOrUpdateCue(hover);

			SoundCueEntry click;
			click.cueName = "UI_Click";
			click.filePath = "Resources/Audio/UI_Click.wav";
			click.bus = AudioBus::UISFX;
			click.volume = 0.95f;
			click.pitchVariance = 0.01f;
			comp.AddOrUpdateCue(click);
		});
	}

	/**
	 * @brief Plays a game combat impact sound via SoundComponent's generic event-cue table with DUAL fallback assets.
	 */
	inline void PlayCombatImpactSound(SoundComponent& soundComp, CombatImpactSoundType impactType, float intensityMultiplier = 1.0f)
	{
		SidechainDuckConfig duck;
		switch (impactType)
		{
		case CombatImpactSoundType::ParryClash:
			duck.enabled = true;
			duck.targetBus = AudioBus::BGM;
			duck.targetVolume = 0.25f;
			duck.attackSpeed = 28.0f;
			duck.holdDuration = 0.32f;
			duck.releaseSpeed = 3.0f;
			soundComp.PlayEventCue("ParryClash", intensityMultiplier, "Resources/Audio/Clash_Parry.wav", AudioBus::CombatSFX, 1.0f, 0.04f, &duck);
			break;

		case CombatImpactSoundType::BlockGuard:
			duck.enabled = true;
			duck.targetBus = AudioBus::BGM;
			duck.targetVolume = 0.55f;
			duck.attackSpeed = 24.0f;
			duck.holdDuration = 0.14f;
			duck.releaseSpeed = 4.0f;
			soundComp.PlayEventCue("BlockGuard", intensityMultiplier, "Resources/Audio/Guard_Block.wav", AudioBus::CombatSFX, 0.95f, 0.05f, &duck);
			break;

		case CombatImpactSoundType::GuardBreak:
			duck.enabled = true;
			duck.targetBus = AudioBus::BGM;
			duck.targetVolume = 0.22f;
			duck.attackSpeed = 30.0f;
			duck.holdDuration = 0.45f;
			duck.releaseSpeed = 2.5f;
			soundComp.PlayEventCue("GuardBreak", intensityMultiplier, "Resources/Audio/Guard_Break.wav", AudioBus::CombatSFX, 1.1f, 0.03f, &duck);
			break;

		case CombatImpactSoundType::FleshHit:
			soundComp.PlayEventCue("FleshHit", intensityMultiplier, "Resources/Audio/Hit_Flesh.wav", AudioBus::CombatSFX, 0.95f, 0.05f, nullptr);
			break;

		case CombatImpactSoundType::HeavyHit:
		{
			const std::string& heavyCue = soundComp.GetEventCue("HeavyHit");
			const std::string& fleshCue = soundComp.GetEventCue("FleshHit");
			if (heavyCue.empty() || heavyCue == "Slash_Heavy" || heavyCue == fleshCue || !soundComp.PlayCue(heavyCue, intensityMultiplier * 1.15f))
			{
				soundComp.PlayEventCue("FleshHit", intensityMultiplier * 1.15f, "Resources/Audio/Hit_Flesh.wav", AudioBus::CombatSFX, 0.95f, 0.05f, nullptr);
			}
			break;
		}
		}
	}
}
