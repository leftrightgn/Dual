#pragma once
#include "CombatBlackBoard.h"
#include <algorithm>

namespace HEIN
{
	/**
	 * @brief PlayerBlackBoard extends CombatBlackBoard with Player-exclusive combat data
	 * (Shield Block Stamina, Guard Boost, Spontaneous Deflect, Partial Parry, Guard Counter).
	 *
	 * Keeps AI/Boss-specific fields (Behaviour Tree node names, tether leash, 6-permutation
	 * boss combo tables) out of the Player's memory footprint and Inspector UI.
	 */
struct PlayerBlackBoard : public CombatBlackBoard
{
	PlayerBlackBoard(Actor* owner)
		: CombatBlackBoard(owner)
	{
		useStamina = true;
		hasGuardCapability = true;
	}

	void InitPlayerDefaults()
	{
	}

#if HEIN_WITH_EDITOR
		void OnInspectorGUI(GameContext& /*gameContext*/) override
		{
			if (ImGui::CollapsingHeader("PlayerBlackBoard", ImGuiTreeNodeFlags_DefaultOpen))
			{
				// -------------------------------------------------------------
				// Prominent & Manageable Stamina Recovery Controls
				// -------------------------------------------------------------
				ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.6f, 1.0f), "=== Stamina & Recovery Rates ===");

				// Live Visual Stamina Meter
				float staminaFraction = (maxBlockStamina > 0.0f) ? std::clamp(currentBlockStamina / maxBlockStamina, 0.0f, 1.0f) : 0.0f;
				char staminaOverlay[64];
				sprintf_s(staminaOverlay, "%.1f / %.1f (%.0f%%)", currentBlockStamina, maxBlockStamina, staminaFraction * 100.0f);
				ImVec4 barColor = (currentBlockStamina <= 0.0f || isBlockBroken) ? ImVec4(0.9f, 0.2f, 0.2f, 1.0f) : ImVec4(0.2f, 0.85f, 0.45f, 1.0f);
				ImGui::PushStyleColor(ImGuiCol_PlotHistogram, barColor);
				ImGui::ProgressBar(staminaFraction, ImVec2(-1.0f, 20.0f), staminaOverlay);
				ImGui::PopStyleColor();

				// Base Stamina Recovery Rate
				if (ImGui::DragFloat("Stamina Recovery Rate (/s)", &staminaRecoveryRate, 0.5f, 0.0f, 300.0f, "%.1f pts/sec"))
				{
					blockRecoveryRate = staminaRecoveryRate;
				}
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Stamina recovered per second during normal movement (standing, walking, running).");
				}

				// Blocking Stamina Recovery Rate
				ImGui::DragFloat("Blocking Stamina Recovery (/s)", &blockHeldRecoveryRate, 0.5f, 0.0f, 150.0f, "%.1f pts/sec");
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Reduced stamina recovered per second while holding shield block.");
				}

				// Quick Tuning Presets
				ImGui::Text("Quick Recovery Presets:");
				ImGui::SameLine();
				if (ImGui::SmallButton("Fast (60/s)"))
				{
					staminaRecoveryRate = 60.0f;
					blockRecoveryRate = 60.0f;
					blockHeldRecoveryRate = 12.0f;
					baseStaminaRegenDelay = 0.30f;
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Normal (40/s)"))
				{
					staminaRecoveryRate = 40.0f;
					blockRecoveryRate = 40.0f;
					blockHeldRecoveryRate = 6.0f;
					baseStaminaRegenDelay = 0.55f;
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Hardcore (20/s)"))
				{
					staminaRecoveryRate = 20.0f;
					blockRecoveryRate = 20.0f;
					blockHeldRecoveryRate = 2.0f;
					baseStaminaRegenDelay = 0.85f;
				}

				// Recovery Delays & Cooldowns
				if (ImGui::TreeNodeEx("Recovery Delays & Cooldowns", ImGuiTreeNodeFlags_None))
				{
					ImGui::DragFloat("Base Stamina Regen Delay (s)", &baseStaminaRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
					ImGui::DragFloat("Exhaustion Penalty Delay (s)", &exhaustedRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
					ImGui::DragFloat("Guard Break Recovery Delay (s)", &guardBreakDelayTimer, 0.1f, 0.0f, 10.0f, "%.2fs");
					ImGui::DragFloat("Block Hit Cooldown (s)", &blockCooldownDuration, 0.01f, 0.01f, 1.0f, "%.2fs");
					ImGui::Text("Active Regen Pause Timer: %.2fs", staminaRegenDelayTimer);
					ImGui::TreePop();
				}

				ImGui::Separator();
				// -------------------------------------------------------------
				// Stamina Capacity & Guard Boost
				// -------------------------------------------------------------
				ImGui::TextColored(ImVec4(0.3f, 0.85f, 1.0f, 1.0f), "Stamina Capacity & Guard Boost");
				ImGui::DragFloat("Max Stamina", &maxBlockStamina, 1.0f, 10.0f, 1000.0f, "%.0f");
				ImGui::DragFloat("Current Stamina", &currentBlockStamina, 0.5f, -30.0f, maxBlockStamina, "%.1f");
				ImGui::DragFloat("Guard Boost (%)", &guardBoost, 0.5f, 0.0f, 100.0f, "%.1f%%");

				ImGui::Separator();
				// -------------------------------------------------------------
				// Deflect & Parry Timing
				// -------------------------------------------------------------
				ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Deflect & Parry Windows");
				ImGui::DragFloat("Parry Active Window (s)", &parryActiveWindow, 0.01f, 0.02f, 0.5f, "%.2fs");
				ImGui::DragFloat("Partial Parry Window (s)", &partialParryWindow, 0.01f, 0.05f, 0.8f, "%.2fs");
				ImGui::Text("Parry Lockout: %.2fs", parryLockoutTimer);
				ImGui::Text("Block Active Timer: %.2fs", blockActiveTimer);

				ImGui::Separator();
				// -------------------------------------------------------------
				// Guard Counter & Stacks
				// -------------------------------------------------------------
				ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.8f, 1.0f), "Guard Counter & Deflect Stacks");
				ImGui::Text("Guard Counter Window: %.2fs", guardCounterWindowTimer);
				ImGui::SliderInt("Deflect Stacks", &deflectStacks, 0, maxDeflectStacks);
				ImGui::Text("Guard Counter Bonus: +%d%%", deflectStacks * 20);

				ImGui::Separator();
				// -------------------------------------------------------------
				// General Locomotion & Status
				// -------------------------------------------------------------
				ImGui::DragFloat("Health", &currentHealth, 0.5f, 0.0f, 1000.0f);
				ImGui::DragFloat("Speed", &currentSpeed, 0.5f, 0.0f, 200.0f);
				ImGui::DragFloat("Turn Speed", &currentTurnSpeed, 0.1f, 0.0f, 50.0f);
				ImGui::Checkbox("Guard Broken", &isBlockBroken);
				ImGui::Checkbox("Is Grounded", &isGrounded);
				ImGui::Checkbox("Is Attacking", &isAttacking);
				ImGui::Checkbox("Is Jumping", &isJumping);
				ImGui::Text("Dodge Cooldown: %.2fs / %.2fs", dodgeCooldownTimer, maxDodgeCooldown);
				ImGui::Text("Move Intent: (%.2f, %.2f, %.2f)", moveIntent.x, moveIntent.y, moveIntent.z);
				ImGui::Text("Velocity: (%.2f, %.2f, %.2f)", currentVelocity.x, currentVelocity.y, currentVelocity.z);
			}
		}
#else
		void OnInspectorGUI(GameContext& /*gameContext*/) override {}
#endif

		nlohmann::json Serialize() override
		{
			nlohmann::json data = IComponent::Serialize();
			data["MaxStamina"] = maxBlockStamina;
			data["StaminaRecoveryRate"] = staminaRecoveryRate;
			data["BlockRecoveryRate"] = blockRecoveryRate;
			data["BlockHeldRecoveryRate"] = blockHeldRecoveryRate;
			data["GuardBoost"] = guardBoost;
			data["BlockCooldownDuration"] = blockCooldownDuration;
			data["BaseStaminaRegenDelay"] = baseStaminaRegenDelay;
			data["ExhaustedRegenDelay"] = exhaustedRegenDelay;
			data["GuardBreakDelayTimer"] = guardBreakDelayTimer;
			data["GuardPhysicalAbsorption"] = guardPhysicalAbsorption;
			data["CurrentSpeed"] = currentSpeed;
			data["CurrentTurnSpeed"] = currentTurnSpeed;
			data["MaxHealth"] = maxHealth;
			data["ParryActiveWindow"] = parryActiveWindow;
			data["PartialParryWindow"] = partialParryWindow;
			return data;
		}

		void Deserialize(const nlohmann::json& data) override
		{
			IComponent::Deserialize(data);
			if (data.contains("MaxStamina")) maxBlockStamina = data["MaxStamina"];
			if (data.contains("StaminaRecoveryRate"))
			{
				staminaRecoveryRate = data["StaminaRecoveryRate"];
				blockRecoveryRate = staminaRecoveryRate;
			}
			else if (data.contains("BlockRecoveryRate"))
			{
				blockRecoveryRate = data["BlockRecoveryRate"];
				staminaRecoveryRate = blockRecoveryRate;
			}
			if (data.contains("BlockHeldRecoveryRate")) blockHeldRecoveryRate = data["BlockHeldRecoveryRate"];
			if (data.contains("GuardBoost")) guardBoost = data["GuardBoost"];
			if (data.contains("BlockCooldownDuration")) blockCooldownDuration = data["BlockCooldownDuration"];
			if (data.contains("BaseStaminaRegenDelay")) baseStaminaRegenDelay = data["BaseStaminaRegenDelay"];
			else if (data.contains("DodgeRegenDelay")) baseStaminaRegenDelay = data["DodgeRegenDelay"];
			if (data.contains("ExhaustedRegenDelay")) exhaustedRegenDelay = data["ExhaustedRegenDelay"];
			if (data.contains("GuardBreakDelayTimer")) guardBreakDelayTimer = data["GuardBreakDelayTimer"];
			if (data.contains("GuardPhysicalAbsorption")) guardPhysicalAbsorption = data["GuardPhysicalAbsorption"];
			if (data.contains("CurrentSpeed")) currentSpeed = data["CurrentSpeed"];
			if (data.contains("CurrentTurnSpeed")) currentTurnSpeed = data["CurrentTurnSpeed"];
			if (data.contains("MaxHealth")) maxHealth = data["MaxHealth"];
			if (data.contains("ParryActiveWindow")) parryActiveWindow = data["ParryActiveWindow"];
			if (data.contains("PartialParryWindow")) partialParryWindow = data["PartialParryWindow"];
		}

		std::string GetComponentName() const override { return "PlayerBlackBoard"; }
	};
}
