#pragma once
#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace HEIN
{
	enum class CombatStance
	{
		Idle,
		Walking,
		AttackWindup,
		OneHand,
		AttackRelese,
		AttackRecovery,
		Parrying,
		Staggered,
		Dodging,
		Strafing,
		Blocking,
		Jumping
	};

	/**
	 * @brief Unified, composable CombatBlackBoard holding locomotion intents, combat stats,
	 * guard/deflect posture, ranged/spell mana & charge state, and AI combo/stagger data
	 * usable by any actor archetype (Melee, Archer, Mage, Boss, Ghost).
	 *
	 * Single-Source-of-Truth Boundaries:
	 * - Health lives exclusively in HealthComponent.
	 * - Lock-on targeting (isLockedOn, targetID, dirToTarget, distanceToTarget) lives in FactionComponent.
	 * - Spawn tether & aggro range live in BehaviourTreeComponent.
	 * - Spell loadouts live in EquipmentLoadoutComponent.
	 */
	struct CombatBlackBoard : public IComponent
	{
		// Physical & Locomotion Reality
		DirectX::SimpleMath::Vector3 currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		bool isGrounded = true;

		// Root Motion State
		bool hasRootMotion = false;
		DirectX::SimpleMath::Vector3 rootMotionVelocity = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 rootMotionDelta = DirectX::SimpleMath::Vector3::Zero;
		bool keepFacingTargetOnDodge = false;
		bool isMovementDirectionLocked = false;

		// Shared Combat & Movement Stats
		bool useStamina = false;
		float currentStamina = 100.0f;
		float maxStamina = 100.0f;
		float minStaminaFloor = -30.0f;
		float staminaRecoveryRate = 40.0f;
		float sprintStaminaDrainPerSec = 10.0f;
		float blockHeldRecoveryRate = 6.0f;
		float baseStaminaRegenDelay = 0.5f;
		float exhaustedRegenDelay = 1.20f;
		float sprintResumeStaminaThreshold = 20.0f;
		float staminaRegenTimer = 0.0f;
		bool lockMovementOnZeroStamina = true;
		CombatStance currentStance = CombatStance::Idle;
		float currentSpeed = 55.0f;
		float currentTurnSpeed = 25.0f;

		bool isAttacking = false;
		bool isJumping = false;
		bool isSprinting = false;
		bool isSprintExhausted = false;
		int maxAirJumps = 0;
		int airJumpsUsed = 0;
		float ungroundedTimer = 0.0f;

		// Allow jumping while grounded, or while air-jump budget remains.
		bool CanJump() const noexcept
		{
			return isGrounded || (airJumpsUsed < maxAirJumps);
		}

		DirectX::SimpleMath::Vector3 moveIntent = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 lookIntent = DirectX::SimpleMath::Vector3::Zero;

		// Shared Dodge Cooldown
		float dodgeCooldownTimer = 0.0f;
		float maxDodgeCooldown = 0.6f;

		// Hit confirmation & anti-combo burst counter
		bool lastAttackHit = false;
		int consecutiveHitsTaken = 0;

		// AI Perception & Target Awareness
		std::string activeNodeName = "None";
		CombatStance targetStance = CombatStance::Idle;
		float targetHealth = 100.0f;
		bool isTargetAttacking = false;

		// AI Leashing & Combat Spacing
		bool isLeashing = false;
		float preferredCombatRange = 25.0f;
		float maxAttackRange = 28.0f;

		// Global AI Timers
		float actionCooldownTimer = 0.0f;
		float elapsedCombatTime = 0.0f;

		// Capability Flags
		bool hasGuardCapability = false;
		bool hasMultiParryStagger = false;

		// Universal Aim & Ranged / Spellcasting Capability
		DirectX::SimpleMath::Vector3 aimWorldTarget = DirectX::SimpleMath::Vector3::Zero;
		bool useMana = false;
		float currentMana = 100.0f;
		float maxMana = 100.0f;
		float manaRecoveryRate = 15.0f;
		float manaRegenDelay = 0.5f;
		float manaRegenTimer = 0.0f;
		float chargeRatio = 0.0f;
		float maxChargeTime = 1.0f;
		std::string projectileSocket = "";
		float insufficientManaFlashTimer = 0.0f;

		// Guard, Block & Deflect Capability
		float guardBoost = 55.0f;
		float blockCooldownDuration = 0.18f;
		float blockCooldownTimer = 0.0f;
		float guardBreakDelayTimer = 2.0f;
		bool isBlockBroken = false;
		float parryStartupWindow = 0.0f;
		float parryActiveWindow = 0.20f;
		float partialParryWindow = 0.32f;
		float parryLockoutTimer = 0.0f;
		float blockActiveTimer = 0.0f;
		float guardCounterWindowTimer = 0.0f;
		int deflectStacks = 0;
		int maxDeflectStacks = 4;
		float guardPhysicalAbsorption = 0.85f;
		float parryStaminaRestore = 20.0f;
		float guardCounterWindowDuration = 0.65f;
		float partialParryStaminaMultiplier = 1.25f;
		float partialParryChipDamageRatio = 0.30f;
		float guardBreakChipDamageRatio = 0.25f;
		float guardBreakPushbackMultiplier = 1.20f;
		float partialParryPushbackMultiplier = 0.60f;
		float blockPushbackMultiplier = 0.35f;
		float heavyBlockPushbackMultiplier = 0.75f;
		float partialParryRegenDelay = 0.80f;
		float blockRegenDelay = 0.80f;
		int parryHitstopFrames = 8;
		int guardCounterHitstopFrames = 9;
		int comboFinisherHitstopFrames = 8;

		// Poise, Multi-Parry Stagger & Combo Bag Capability
		bool hasBeenSeenByPlayer = false;
		int currentParryCount = 0;
		int parriesRequiredForStagger = 2;
		int phase2ParriesRequired = 3;
		float phase2HealthThresholdPct = 0.50f;
		float parryDecayTimer = 0.0f;
		float parryDecayDelay = 8.0f;
		std::vector<std::string> activeComboSequence;
		std::string activeComboPatternName = "123";
		int comboIndex = 0;
		std::vector<int> comboPatternBag;
		int lastComboPatternIndex = -1;

		// Soul Slingshot Surge & Parry Cooldown Reset (generic across any combat actor)
		float soulSurgeTimer = 0.0f;
		float soulSurgeDamageMultiplier = 1.0f;
		float soulSurgeStaminaDamageMultiplier = 1.0f;
		bool parryResetSwapPending = false;

		// Non-lethal sparring mode: prevents lethal blows below 1 HP and auto-heals after brief downtime.
		bool nonLethalCombat = false;
		// Protects targets from dropping below 1 HP on this actor's hits while still letting this actor be defeated.
		bool nonLethalOutgoing = false;
		float outgoingDamageMultiplier = 1.0f;
		float practiceAutoHealDelay = 2.0f;
		float practiceRecoveryTimer = 0.0f;
		bool wasMovementStaminaLocked = false;

		CombatBlackBoard(Actor* owner)
			: IComponent(owner)
		{
		}

		virtual ~CombatBlackBoard() = default;

		void Update(float deltaTime) override
		{
			if (insufficientManaFlashTimer > 0.0f)
			{
				insufficientManaFlashTimer = std::max(0.0f, insufficientManaFlashTimer - deltaTime);
			}
			// Decay temporary post-swap surge buff back to baseline once its timer runs out.
			if (soulSurgeTimer > 0.0f)
			{
				soulSurgeTimer = std::max(0.0f, soulSurgeTimer - deltaTime);
				if (soulSurgeTimer <= 0.0f)
				{
					soulSurgeDamageMultiplier = 1.0f;
					soulSurgeStaminaDamageMultiplier = 1.0f;
				}
			}
			// Auto-restore health on non-lethal sparring actors once combat pauses briefly.
			if (nonLethalCombat && practiceRecoveryTimer > 0.0f)
			{
				practiceRecoveryTimer = std::max(0.0f, practiceRecoveryTimer - deltaTime);
				if (practiceRecoveryTimer <= 0.0f && m_owner)
				{
					if (auto* health = m_owner->GetComponent<HealthComponent>())
					{
						if (health->GetCurrentHealth() < health->GetMaxHealth())
						{
							health->SetCurrentHealth(health->GetMaxHealth());
						}
					}
				}
			}
		}

		void RollNextBossComboPattern()
		{
			static const std::vector<std::vector<std::string>> kPatterns = {
				{ "Combo1", "Combo2", "Combo3" },
				{ "Combo1", "Combo3", "Combo2" },
				{ "Combo2", "Combo1", "Combo3" },
				{ "Combo2", "Combo3", "Combo1" },
				{ "Combo3", "Combo1", "Combo2" },
				{ "Combo3", "Combo2", "Combo1" }
			};
			static const char* kPatternNames[] = {
				"123", "132", "213", "231", "312", "321"
			};

			static thread_local std::mt19937 rng{ std::random_device{}() };
			if (comboPatternBag.empty())
			{
				comboPatternBag = { 0, 1, 2, 3, 4, 5 };
				std::shuffle(comboPatternBag.begin(), comboPatternBag.end(), rng);
				if (comboPatternBag.back() == lastComboPatternIndex && comboPatternBag.size() > 1)
				{
					std::swap(comboPatternBag.back(), comboPatternBag[0]);
				}
			}

			int chosenIdx = comboPatternBag.back();
			comboPatternBag.pop_back();
			lastComboPatternIndex = chosenIdx;

			activeComboSequence = kPatterns[chosenIdx];
			activeComboPatternName = kPatternNames[chosenIdx];
			comboIndex = 0;
		}

		bool CanGuard() const noexcept { return hasGuardCapability; }
		bool UsesMultiParryStagger() const noexcept { return hasMultiParryStagger; }

		bool HasAvailableStamina() const noexcept
		{
			if (!useStamina) return true;
			return !isBlockBroken && currentStamina > 0.0f;
		}

		// Gate sprinting on available stamina and exhaustion recovery without ever affecting normal walking.
		bool CanSprint() const noexcept
		{
			if (!useStamina) return true;
			return !isSprintExhausted && HasAvailableStamina();
		}

		// Lock movement while stamina is depleted (or guard-broken) to push the player toward a Soul Sling swap.
		bool IsMovementStaminaLocked() const noexcept
		{
			if (!useStamina || !lockMovementOnZeroStamina) return false;
			return isBlockBroken || currentStamina <= 0.0f;
		}

		void ConsumeStamina(float cost, float regenDelay = -1.0f) noexcept
		{
			if (!useStamina || cost <= 0.0f) return;
			currentStamina = std::max(minStaminaFloor, currentStamina - cost);
			if (currentStamina <= 0.0f)
			{
				isSprintExhausted = true;
			}
			staminaRegenTimer = (currentStamina <= 0.0f)
				? exhaustedRegenDelay
				: ((regenDelay >= 0.0f) ? regenDelay : baseStaminaRegenDelay);
		}

		bool HasAvailableMana(float cost = 0.0f) const noexcept
		{
			if (!useMana || cost <= 0.0f) return true;
			return currentMana >= cost;
		}

		bool ConsumeMana(float cost, float regenDelay = -1.0f) noexcept
		{
			if (!useMana || cost <= 0.0f) return true;
			if (currentMana < cost) return false;
			currentMana = std::max(0.0f, currentMana - cost);
			manaRegenTimer = (regenDelay >= 0.0f) ? regenDelay : manaRegenDelay;
			return true;
		}

		nlohmann::json Serialize() override
		{
			nlohmann::json data = IComponent::Serialize();
			data["CurrentSpeed"] = currentSpeed;
			data["CurrentTurnSpeed"] = currentTurnSpeed;
			data["MaxAirJumps"] = maxAirJumps;
			data["PreferredCombatRange"] = preferredCombatRange;
			data["MaxAttackRange"] = maxAttackRange;
			data["UseStamina"] = useStamina;
			data["MaxStamina"] = maxStamina;
			data["CurrentStamina"] = currentStamina;
			data["StaminaRecoveryRate"] = staminaRecoveryRate;
			data["SprintStaminaDrainPerSec"] = sprintStaminaDrainPerSec;
			data["BlockHeldRecoveryRate"] = blockHeldRecoveryRate;
			data["BaseStaminaRegenDelay"] = baseStaminaRegenDelay;
			data["ExhaustedRegenDelay"] = exhaustedRegenDelay;
			data["SprintResumeStaminaThreshold"] = sprintResumeStaminaThreshold;
			data["LockMovementOnZeroStamina"] = lockMovementOnZeroStamina;
			data["HasGuardCapability"] = hasGuardCapability;
			data["GuardBoost"] = guardBoost;
			data["BlockCooldownDuration"] = blockCooldownDuration;
			data["GuardBreakDelayTimer"] = guardBreakDelayTimer;
			data["GuardPhysicalAbsorption"] = guardPhysicalAbsorption;
			data["ParryActiveWindow"] = parryActiveWindow;
			data["PartialParryWindow"] = partialParryWindow;
			data["HasMultiParryStagger"] = hasMultiParryStagger;
			data["ParriesRequiredForStagger"] = parriesRequiredForStagger;
			data["Phase2ParriesRequired"] = phase2ParriesRequired;
			data["Phase2HealthThresholdPct"] = phase2HealthThresholdPct;
			data["ParryDecayDelay"] = parryDecayDelay;
			data["HasBeenSeenByPlayer"] = hasBeenSeenByPlayer;
			data["UseMana"] = useMana;
			data["CurrentMana"] = currentMana;
			data["MaxMana"] = maxMana;
			data["ManaRecoveryRate"] = manaRecoveryRate;
			data["ManaRegenDelay"] = manaRegenDelay;
			data["MaxChargeTime"] = maxChargeTime;
			data["ProjectileSocket"] = projectileSocket;
			data["NonLethalCombat"] = nonLethalCombat;
			data["NonLethalOutgoing"] = nonLethalOutgoing;
			data["OutgoingDamageMultiplier"] = outgoingDamageMultiplier;
			data["PracticeAutoHealDelay"] = practiceAutoHealDelay;
			return data;
		}

		void Deserialize(const nlohmann::json& data) override
		{
			IComponent::Deserialize(data);
			if (data.contains("CurrentSpeed")) currentSpeed = data["CurrentSpeed"];
			if (data.contains("CurrentTurnSpeed")) currentTurnSpeed = data["CurrentTurnSpeed"];
			if (data.contains("MaxAirJumps")) maxAirJumps = std::max(0, data["MaxAirJumps"].get<int>());
			if (data.contains("PreferredCombatRange")) preferredCombatRange = data["PreferredCombatRange"];
			if (data.contains("MaxAttackRange")) maxAttackRange = data["MaxAttackRange"];
			if (data.contains("UseStamina")) useStamina = data["UseStamina"];
			if (data.contains("MaxStamina")) maxStamina = data["MaxStamina"];
			else if (data.contains("MaxBlockStamina")) maxStamina = data["MaxBlockStamina"];
			if (data.contains("CurrentStamina")) currentStamina = data["CurrentStamina"];
			else if (data.contains("CurrentBlockStamina")) currentStamina = data["CurrentBlockStamina"];
			else if (data.contains("MaxStamina") || data.contains("MaxBlockStamina")) currentStamina = maxStamina;

			if (data.contains("StaminaRecoveryRate")) staminaRecoveryRate = data["StaminaRecoveryRate"];
			else if (data.contains("BlockRecoveryRate")) staminaRecoveryRate = data["BlockRecoveryRate"];
			else if (data.contains("BaseStaminaRecoveryRate")) staminaRecoveryRate = data["BaseStaminaRecoveryRate"];
			if (data.contains("SprintStaminaDrainPerSec")) sprintStaminaDrainPerSec = data["SprintStaminaDrainPerSec"];
			if (data.contains("BlockHeldRecoveryRate")) blockHeldRecoveryRate = data["BlockHeldRecoveryRate"];
			if (data.contains("BaseStaminaRegenDelay")) baseStaminaRegenDelay = data["BaseStaminaRegenDelay"];
			else if (data.contains("DodgeRegenDelay")) baseStaminaRegenDelay = data["DodgeRegenDelay"];
			if (data.contains("ExhaustedRegenDelay")) exhaustedRegenDelay = data["ExhaustedRegenDelay"];
			if (data.contains("SprintResumeStaminaThreshold")) sprintResumeStaminaThreshold = data["SprintResumeStaminaThreshold"];
			if (data.contains("LockMovementOnZeroStamina")) lockMovementOnZeroStamina = data["LockMovementOnZeroStamina"];

			if (data.contains("HasGuardCapability")) hasGuardCapability = data["HasGuardCapability"];
			if (data.contains("GuardBoost")) guardBoost = data["GuardBoost"];
			if (data.contains("BlockCooldownDuration")) blockCooldownDuration = data["BlockCooldownDuration"];
			if (data.contains("GuardBreakDelayTimer")) guardBreakDelayTimer = data["GuardBreakDelayTimer"];
			if (data.contains("GuardPhysicalAbsorption")) guardPhysicalAbsorption = data["GuardPhysicalAbsorption"];
			if (data.contains("ParryActiveWindow")) parryActiveWindow = data["ParryActiveWindow"];
			if (data.contains("PartialParryWindow")) partialParryWindow = data["PartialParryWindow"];

			if (data.contains("HasMultiParryStagger")) hasMultiParryStagger = data["HasMultiParryStagger"];
			if (data.contains("ParriesRequiredForStagger")) parriesRequiredForStagger = data["ParriesRequiredForStagger"];
			if (data.contains("Phase2ParriesRequired")) phase2ParriesRequired = data["Phase2ParriesRequired"];
			if (data.contains("Phase2HealthThresholdPct")) phase2HealthThresholdPct = data["Phase2HealthThresholdPct"];
			if (data.contains("ParryDecayDelay")) parryDecayDelay = data["ParryDecayDelay"];
			if (data.contains("HasBeenSeenByPlayer")) hasBeenSeenByPlayer = data["HasBeenSeenByPlayer"];

			if (data.contains("UseMana")) useMana = data["UseMana"];
			if (data.contains("CurrentMana")) currentMana = data["CurrentMana"];
			if (data.contains("MaxMana")) maxMana = data["MaxMana"];
			if (data.contains("ManaRecoveryRate")) manaRecoveryRate = data["ManaRecoveryRate"];
			if (data.contains("ManaRegenDelay")) manaRegenDelay = data["ManaRegenDelay"];
			if (data.contains("MaxChargeTime")) maxChargeTime = data["MaxChargeTime"];
			if (data.contains("ProjectileSocket")) projectileSocket = data["ProjectileSocket"];
			if (data.contains("NonLethalCombat")) nonLethalCombat = data["NonLethalCombat"];
			if (data.contains("NonLethalOutgoing")) nonLethalOutgoing = data["NonLethalOutgoing"];
			if (data.contains("OutgoingDamageMultiplier")) outgoingDamageMultiplier = std::clamp(data["OutgoingDamageMultiplier"].get<float>(), 0.05f, 5.0f);
			if (data.contains("PracticeAutoHealDelay")) practiceAutoHealDelay = std::max(0.1f, data["PracticeAutoHealDelay"].get<float>());
		}

#if HEIN_WITH_EDITOR
		void OnInspectorGUI(GameContext& /*gameContext*/) override
		{
			if (ImGui::CollapsingHeader("CombatBlackBoard", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "AI Node: %s", activeNodeName.c_str());
				ImGui::Checkbox("Use Stamina", &useStamina);
				if (useStamina)
				{
					const float staminaFraction = (maxStamina > 0.0f) ? std::clamp(currentStamina / maxStamina, 0.0f, 1.0f) : 0.0f;
					char staminaOverlay[64];
					sprintf_s(staminaOverlay, "%.1f / %.1f (%.0f%%)", currentStamina, maxStamina, staminaFraction * 100.0f);
					const ImVec4 barColor = (currentStamina <= 0.0f || isBlockBroken) ? ImVec4(0.9f, 0.2f, 0.2f, 1.0f) : ImVec4(0.2f, 0.85f, 0.45f, 1.0f);
					ImGui::PushStyleColor(ImGuiCol_PlotHistogram, barColor);
					ImGui::ProgressBar(staminaFraction, ImVec2(-1.0f, 18.0f), staminaOverlay);
					ImGui::PopStyleColor();

					ImGui::DragFloat("Max Stamina", &maxStamina, 1.0f, 10.0f, 1000.0f, "%.0f");
					ImGui::DragFloat("Current Stamina", &currentStamina, 0.5f, minStaminaFloor, maxStamina, "%.1f");
					ImGui::DragFloat("Stamina Recovery (/s)", &staminaRecoveryRate, 0.5f, 0.0f, 300.0f, "%.1f pts/sec");
					ImGui::DragFloat("Sprint Stamina Drain (/s)", &sprintStaminaDrainPerSec, 0.5f, 0.0f, 100.0f, "%.1f pts/sec");
					ImGui::DragFloat("Base Stamina Regen Delay (s)", &baseStaminaRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
					ImGui::DragFloat("Exhausted Regen Delay (s)", &exhaustedRegenDelay, 0.05f, 0.0f, 5.0f, "%.2fs");
					ImGui::DragFloat("Sprint Resume Threshold", &sprintResumeStaminaThreshold, 1.0f, 0.0f, maxStamina, "%.0f");
					ImGui::Checkbox("Lock Movement At 0 Stamina", &lockMovementOnZeroStamina);
					ImGui::Text("Active Regen Timer: %.2fs", staminaRegenTimer);

					ImGui::Text("Quick Recovery Presets:");
					ImGui::SameLine();
					if (ImGui::SmallButton("Fast (60/s)"))
					{
						staminaRecoveryRate = 60.0f;
						blockHeldRecoveryRate = 12.0f;
						baseStaminaRegenDelay = 0.30f;
					}
					ImGui::SameLine();
					if (ImGui::SmallButton("Normal (40/s)"))
					{
						staminaRecoveryRate = 40.0f;
						blockHeldRecoveryRate = 6.0f;
						baseStaminaRegenDelay = 0.55f;
					}
					ImGui::SameLine();
					if (ImGui::SmallButton("Hardcore (20/s)"))
					{
						staminaRecoveryRate = 20.0f;
						blockHeldRecoveryRate = 2.0f;
						baseStaminaRegenDelay = 0.85f;
					}
				}
				ImGui::DragFloat("Speed", &currentSpeed, 0.5f, 0.0f, 200.0f);
				ImGui::DragFloat("Turn Speed", &currentTurnSpeed, 0.1f, 0.0f, 50.0f);
				ImGui::DragFloat("Preferred Combat Range", &preferredCombatRange, 1.0f, 5.0f, 300.0f);
				ImGui::DragFloat("Max Attack Range", &maxAttackRange, 1.0f, 5.0f, 400.0f);
				ImGui::Checkbox("Is Grounded", &isGrounded);
				ImGui::Checkbox("Is Attacking", &isAttacking);
				ImGui::Checkbox("Is Leashing", &isLeashing);
				ImGui::Checkbox("Is Jumping", &isJumping);
				ImGui::DragInt("Max Air Jumps", &maxAirJumps, 1, 0, 5);
				if (const auto* faction = m_owner ? m_owner->GetComponent<FactionComponent>() : nullptr)
				{
					ImGui::Text("Target Distance (Faction): %.2f", faction->GetDistanceToTarget());
				}
				ImGui::Text("Move Intent: (%.2f, %.2f, %.2f)", moveIntent.x, moveIntent.y, moveIntent.z);
				ImGui::Text("Look Intent: (%.2f, %.2f, %.2f)", lookIntent.x, lookIntent.y, lookIntent.z);
				ImGui::Text("Velocity: (%.2f, %.2f, %.2f)", currentVelocity.x, currentVelocity.y, currentVelocity.z);

				ImGui::Checkbox("Has Guard Capability", &hasGuardCapability);
				if (hasGuardCapability && ImGui::TreeNode("Guard & Deflect Tuning"))
				{
					ImGui::DragFloat("Blocking Stamina Recovery (/s)", &blockHeldRecoveryRate, 0.5f, 0.0f, 150.0f, "%.1f pts/sec");
					ImGui::DragFloat("Guard Boost (%)", &guardBoost, 0.5f, 0.0f, 100.0f, "%.1f%%");
					ImGui::DragFloat("Guard Break Recovery Delay (s)", &guardBreakDelayTimer, 0.1f, 0.0f, 10.0f, "%.2fs");
					ImGui::DragFloat("Block Hit Cooldown (s)", &blockCooldownDuration, 0.01f, 0.01f, 1.0f, "%.2fs");
					ImGui::DragFloat("Guard Physical Absorption", &guardPhysicalAbsorption, 0.01f, 0.0f, 1.0f);
					ImGui::DragFloat("Parry Active Window (s)", &parryActiveWindow, 0.01f, 0.02f, 0.5f, "%.2fs");
					ImGui::DragFloat("Partial Parry Window (s)", &partialParryWindow, 0.01f, 0.05f, 0.8f, "%.2fs");
					ImGui::SliderInt("Deflect Stacks", &deflectStacks, 0, maxDeflectStacks);
					ImGui::Text("Guard Counter Window: %.2fs | Bonus: +%d%%", guardCounterWindowTimer, deflectStacks * 20);
					ImGui::Checkbox("Guard Broken", &isBlockBroken);
					ImGui::TreePop();
				}

				ImGui::Checkbox("Has Multi-Parry Stagger", &hasMultiParryStagger);
				if (hasMultiParryStagger && ImGui::TreeNode("Multi-Parry Stagger & Combo Bag"))
				{
					if (!activeComboSequence.empty())
					{
						ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "Combo Pattern: %s (Step %d/%d)",
							activeComboPatternName.c_str(),
							comboIndex + 1,
							static_cast<int>(activeComboSequence.size()));
					}
					const auto* ownerHealth = m_owner ? m_owner->GetComponent<HealthComponent>() : nullptr;
					const float hpPct = (ownerHealth && ownerHealth->GetMaxHealth() > 0.0f)
						? (ownerHealth->GetCurrentHealth() / ownerHealth->GetMaxHealth())
						: 1.0f;
					const bool isPhase2 = (hpPct <= phase2HealthThresholdPct);
					const int reqParries = isPhase2 ? phase2ParriesRequired : parriesRequiredForStagger;
					ImGui::Text("Parry Count: %d / %d (%s)", currentParryCount, reqParries, isPhase2 ? "Phase 2" : "Phase 1");
					ImGui::DragInt("Parries Required (Phase 1)", &parriesRequiredForStagger, 1, 1, 10);
					ImGui::DragInt("Phase 2 Parries Required", &phase2ParriesRequired, 1, 1, 10);
					ImGui::DragFloat("Phase 2 HP Threshold", &phase2HealthThresholdPct, 0.01f, 0.05f, 1.0f);
					ImGui::DragFloat("Parry Decay Delay (s)", &parryDecayDelay, 0.1f, 0.5f, 30.0f);
					const float decayProgress = (parryDecayDelay > 0.0f) ? (parryDecayTimer / parryDecayDelay) : 0.0f;
					ImGui::ProgressBar(decayProgress, ImVec2(0.0f, 0.0f), "Parry Decay");
					ImGui::TreePop();
				}

				ImGui::Checkbox("Non-Lethal Sparring Mode", &nonLethalCombat);
				ImGui::Checkbox("Non-Lethal Outgoing Hits", &nonLethalOutgoing);
				ImGui::DragFloat("Outgoing Damage Scale", &outgoingDamageMultiplier, 0.05f, 0.05f, 5.0f, "%.2fx");
				if (nonLethalCombat)
				{
					ImGui::DragFloat("Practice Auto-Heal Delay (s)", &practiceAutoHealDelay, 0.1f, 0.2f, 15.0f, "%.1fs");
				}
				ImGui::Checkbox("Use Mana", &useMana);
				if (useMana)
				{
					ImGui::DragFloat("Current Mana", &currentMana, 0.5f, 0.0f, maxMana);
					ImGui::DragFloat("Max Mana", &maxMana, 1.0f, 1.0f, 1000.0f);
					ImGui::DragFloat("Mana Recovery Rate", &manaRecoveryRate, 0.5f, 0.0f, 300.0f);
					ImGui::DragFloat("Mana Regen Delay (s)", &manaRegenDelay, 0.05f, 0.0f, 5.0f);
					ImGui::DragFloat("Max Charge Time (s)", &maxChargeTime, 0.05f, 0.1f, 10.0f);
					char socketBuf[128] = {};
					sprintf_s(socketBuf, "%s", projectileSocket.c_str());
					if (ImGui::InputText("Projectile Socket", socketBuf, sizeof(socketBuf)))
					{
						projectileSocket = socketBuf;
					}
				}
			}
		}
#else
		void OnInspectorGUI(GameContext& /*gameContext*/) override {}
#endif

		std::string GetComponentName() const override { return "CombatBlackBoard"; }
	};
}
