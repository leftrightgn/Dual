#pragma once
#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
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

	struct SpellSlotEntry
	{
		std::string displayName = "Arcane Bolt";
		std::string targetStateName = "Attack1";
		std::string iconStyle = "Bolt";
		std::string iconTexPath = "";
		std::string keybindLabel = "";
		float manaCost = 15.0f;
		float cooldownDuration = 0.0f;
		float cooldownRemaining = 0.0f;
		DirectX::SimpleMath::Vector4 accentColor = DirectX::SimpleMath::Vector4(0.30f, 0.80f, 1.0f, 1.0f);
	};

	/**
	 * @brief Unified, composable CombatBlackBoard holding locomotion intents, combat stats,
	 * guard/deflect posture, ranged/spell mana & charge state, and AI combo/stagger data
	 * usable by any actor archetype (Melee, Archer, Mage, Boss, Ghost).
	 */
	struct CombatBlackBoard : public IComponent
	{
		// Physical & Locomotion Reality
		DirectX::SimpleMath::Vector3 currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		bool isGrounded = true;
		DirectX::SimpleMath::Vector3 dirToTarget = DirectX::SimpleMath::Vector3::Zero;
		float distanceToTarget = 0.0f;

		// Root Motion State
		bool hasRootMotion = false;
		DirectX::SimpleMath::Vector3 rootMotionVelocity = DirectX::SimpleMath::Vector3::Zero;
		DirectX::SimpleMath::Vector3 rootMotionDelta = DirectX::SimpleMath::Vector3::Zero;

		// Target Lock-On & Alignment
		bool isLockedOn = false;
		HEIN::ActorID lockedTargetID = HEIN::INVALID_ACTOR_ID;
		bool keepFacingTargetOnDodge = false;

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
		float staminaRegenTimer = 0.0f;
		float currentHealth = 100.0f;
		float maxHealth = 100.0f;
		CombatStance currentStance = CombatStance::Idle;
		float currentSpeed = 55.0f;
		float currentTurnSpeed = 25.0f;

		bool isAttacking = false;
		bool isJumping = false;
		bool isSprinting = false;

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

		// Territorial Leashing & Bounds
		bool isLeashing = false;
		bool hasSetSpawnPosition = false;
		DirectX::SimpleMath::Vector3 spawnPosition = DirectX::SimpleMath::Vector3::Zero;
		float aggroRange = 80.0f;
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

		// Generic Spell / Ability Loadout (Data-Driven Elden Ring Style Quick Slots)
		std::vector<SpellSlotEntry> spellLoadout;
		int activeSpellIndex = 0;
		float insufficientManaFlashTimer = 0.0f;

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
			for (auto& spell : spellLoadout)
			{
				if (spell.cooldownRemaining > 0.0f)
				{
					spell.cooldownRemaining = std::max(0.0f, spell.cooldownRemaining - deltaTime);
				}
			}
		}

		const SpellSlotEntry* GetActiveSpell() const noexcept
		{
			if (spellLoadout.empty()) return nullptr;
			const int idx = std::clamp(activeSpellIndex, 0, static_cast<int>(spellLoadout.size()) - 1);
			return &spellLoadout[static_cast<size_t>(idx)];
		}

		const SpellSlotEntry* GetNextSpell() const noexcept
		{
			if (spellLoadout.empty()) return nullptr;
			const int nextIdx = (std::clamp(activeSpellIndex, 0, static_cast<int>(spellLoadout.size()) - 1) + 1)
				% static_cast<int>(spellLoadout.size());
			return &spellLoadout[static_cast<size_t>(nextIdx)];
		}

		void CycleActiveSpell() noexcept
		{
			if (spellLoadout.empty()) return;
			activeSpellIndex = (activeSpellIndex + 1) % static_cast<int>(spellLoadout.size());
		}

		void ResetSpellSlot() noexcept
		{
			activeSpellIndex = 0;
		}

		void SelectSpellSlot(int slotIndex) noexcept
		{
			if (spellLoadout.empty()) return;
			if (slotIndex >= 0 && slotIndex < static_cast<int>(spellLoadout.size()))
			{
				activeSpellIndex = slotIndex;
			}
		}

		const SpellSlotEntry* FindSpellByState(const std::string& stateName) const noexcept
		{
			if (stateName.empty()) return nullptr;
			for (const auto& spell : spellLoadout)
			{
				if (spell.targetStateName == stateName)
				{
					return &spell;
				}
			}
			return nullptr;
		}

		bool IsSpellOnCooldown(const std::string& stateName) const noexcept
		{
			const SpellSlotEntry* spell = FindSpellByState(stateName);
			return (spell != nullptr && spell->cooldownDuration > 0.0f && spell->cooldownRemaining > 0.0f);
		}

		void TriggerSpellCooldown(const std::string& stateName) noexcept
		{
			if (stateName.empty()) return;
			for (auto& spell : spellLoadout)
			{
				if (spell.targetStateName == stateName && spell.cooldownDuration > 0.0f)
				{
					spell.cooldownRemaining = spell.cooldownDuration;
				}
			}
		}

		void ResetSpellCooldowns() noexcept
		{
			for (auto& spell : spellLoadout)
			{
				spell.cooldownRemaining = 0.0f;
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

		void ConsumeStamina(float cost, float regenDelay = -1.0f) noexcept
		{
			if (!useStamina || cost <= 0.0f) return;
			currentStamina = std::max(minStaminaFloor, currentStamina - cost);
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
			data["CurrentHealth"] = currentHealth;
			data["MaxHealth"] = maxHealth;
			data["CurrentSpeed"] = currentSpeed;
			data["CurrentTurnSpeed"] = currentTurnSpeed;
			data["AggroRange"] = aggroRange;
			data["PreferredCombatRange"] = preferredCombatRange;
			data["MaxAttackRange"] = maxAttackRange;
			data["SpawnPosition"] = nlohmann::json::array({ spawnPosition.x, spawnPosition.y, spawnPosition.z });
			data["HasSetSpawnPosition"] = hasSetSpawnPosition;
			data["UseStamina"] = useStamina;
			data["MaxStamina"] = maxStamina;
			data["CurrentStamina"] = currentStamina;
			data["StaminaRecoveryRate"] = staminaRecoveryRate;
			data["SprintStaminaDrainPerSec"] = sprintStaminaDrainPerSec;
			data["BlockHeldRecoveryRate"] = blockHeldRecoveryRate;
			data["BaseStaminaRegenDelay"] = baseStaminaRegenDelay;
			data["ExhaustedRegenDelay"] = exhaustedRegenDelay;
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
			data["ActiveSpellIndex"] = activeSpellIndex;
			nlohmann::json loadoutArr = nlohmann::json::array();
			for (const auto& entry : spellLoadout)
			{
				nlohmann::json item;
				item["DisplayName"] = entry.displayName;
				item["TargetStateName"] = entry.targetStateName;
				item["IconStyle"] = entry.iconStyle;
				item["IconTexPath"] = entry.iconTexPath;
				item["KeybindLabel"] = entry.keybindLabel;
				item["ManaCost"] = entry.manaCost;
				item["CooldownDuration"] = entry.cooldownDuration;
				item["AccentColor"] = { entry.accentColor.x, entry.accentColor.y, entry.accentColor.z, entry.accentColor.w };
				loadoutArr.push_back(item);
			}
			data["SpellLoadout"] = loadoutArr;
			return data;
		}

		void Deserialize(const nlohmann::json& data) override
		{
			IComponent::Deserialize(data);
			if (data.contains("CurrentHealth")) currentHealth = data["CurrentHealth"];
			if (data.contains("MaxHealth")) maxHealth = data["MaxHealth"];
			if (data.contains("CurrentSpeed")) currentSpeed = data["CurrentSpeed"];
			if (data.contains("CurrentTurnSpeed")) currentTurnSpeed = data["CurrentTurnSpeed"];
			if (data.contains("AggroRange")) aggroRange = data["AggroRange"];
			if (data.contains("PreferredCombatRange")) preferredCombatRange = data["PreferredCombatRange"];
			if (data.contains("MaxAttackRange")) maxAttackRange = data["MaxAttackRange"];
			if (data.contains("HasSetSpawnPosition")) hasSetSpawnPosition = data["HasSetSpawnPosition"];
			if (data.contains("SpawnPosition") && data["SpawnPosition"].is_array() && data["SpawnPosition"].size() == 3)
			{
				spawnPosition = DirectX::SimpleMath::Vector3(data["SpawnPosition"][0], data["SpawnPosition"][1], data["SpawnPosition"][2]);
			}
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
			if (data.contains("ActiveSpellIndex") && data["ActiveSpellIndex"].is_number())
			{
				activeSpellIndex = data["ActiveSpellIndex"].get<int>();
			}
			if (data.contains("SpellLoadout") && data["SpellLoadout"].is_array())
			{
				spellLoadout.clear();
				for (const auto& item : data["SpellLoadout"])
				{
					if (!item.is_object()) continue;
					SpellSlotEntry entry;
					entry.displayName = item.value("DisplayName", std::string("Spell"));
					entry.targetStateName = item.value("TargetStateName", std::string("Attack1"));
					entry.iconStyle = item.value("IconStyle", std::string("Bolt"));
					entry.iconTexPath = item.value("IconTexPath", std::string(""));
					entry.keybindLabel = item.value("KeybindLabel", std::string(""));
					entry.manaCost = item.value("ManaCost", 0.0f);
					entry.cooldownDuration = item.value("CooldownDuration", 0.0f);
					entry.cooldownRemaining = 0.0f;
					if (item.contains("AccentColor") && item["AccentColor"].is_array() && item["AccentColor"].size() >= 4)
					{
						entry.accentColor = DirectX::SimpleMath::Vector4(
							item["AccentColor"][0].get<float>(),
							item["AccentColor"][1].get<float>(),
							item["AccentColor"][2].get<float>(),
							item["AccentColor"][3].get<float>()
						);
					}
					spellLoadout.push_back(entry);
				}
				if (!spellLoadout.empty())
				{
					activeSpellIndex = std::clamp(activeSpellIndex, 0, static_cast<int>(spellLoadout.size()) - 1);
				}
			}
		}

#if HEIN_WITH_EDITOR
		void OnInspectorGUI(GameContext& /*gameContext*/) override
		{
			if (ImGui::CollapsingHeader("CombatBlackBoard", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "AI Node: %s", activeNodeName.c_str());
				ImGui::DragFloat("Health", &currentHealth, 0.5f, 0.0f, 1000.0f);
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
				ImGui::DragFloat("Aggro Range", &aggroRange, 1.0f, 10.0f, 300.0f);
				ImGui::DragFloat("Preferred Combat Range", &preferredCombatRange, 1.0f, 5.0f, 300.0f);
				ImGui::DragFloat("Max Attack Range", &maxAttackRange, 1.0f, 5.0f, 400.0f);
				ImGui::DragFloat3("Spawn Position", &spawnPosition.x, 0.1f);
				ImGui::Checkbox("Is Grounded", &isGrounded);
				ImGui::Checkbox("Is Attacking", &isAttacking);
				ImGui::Checkbox("Is Leashing", &isLeashing);
				ImGui::Checkbox("Is Jumping", &isJumping);
				ImGui::Text("Target Distance: %.2f", distanceToTarget);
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
					const bool isPhase2 = (maxHealth > 0.0f) ? ((currentHealth / maxHealth) <= phase2HealthThresholdPct) : false;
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

				if (ImGui::TreeNode("Spell Loadout (Quick Slots)"))
				{
					if (!spellLoadout.empty())
					{
						ImGui::SliderInt("Active Spell Index", &activeSpellIndex, 0, static_cast<int>(spellLoadout.size() - 1));
					}
					if (ImGui::Button("+ Add Spell Slot"))
					{
						spellLoadout.push_back(SpellSlotEntry());
					}
					for (size_t i = 0; i < spellLoadout.size(); ++i)
					{
						ImGui::PushID(static_cast<int>(i));
						auto& s = spellLoadout[i];
						if (ImGui::TreeNode((s.displayName + " -> " + s.targetStateName + "###Spell_" + std::to_string(i)).c_str()))
						{
							char nameBuf[64] = {};
							sprintf_s(nameBuf, "%s", s.displayName.c_str());
							if (ImGui::InputText("Display Name", nameBuf, sizeof(nameBuf))) s.displayName = nameBuf;

							char stateBuf[64] = {};
							sprintf_s(stateBuf, "%s", s.targetStateName.c_str());
							if (ImGui::InputText("Target State", stateBuf, sizeof(stateBuf))) s.targetStateName = stateBuf;

							char texBuf[256] = {};
							strncpy_s(texBuf, s.iconTexPath.c_str(), sizeof(texBuf) - 1);
							if (ImGui::InputText("Custom Icon Path", texBuf, sizeof(texBuf))) s.iconTexPath = texBuf;

							char keyBuf[32] = {};
							strncpy_s(keyBuf, s.keybindLabel.c_str(), sizeof(keyBuf) - 1);
							if (ImGui::InputText("Key Label Override", keyBuf, sizeof(keyBuf))) s.keybindLabel = keyBuf;

							const char* kIconStyles[] = { "Bolt", "Fan", "Barrier", "Meteor" };
							int styleIdx = 0;
							for (int k = 0; k < 4; ++k)
							{
								if (s.iconStyle == kIconStyles[k]) { styleIdx = k; break; }
							}
							if (ImGui::Combo("Fallback Procedural Crest", &styleIdx, kIconStyles, 4)) s.iconStyle = kIconStyles[styleIdx];

							ImGui::DragFloat("Mana Cost", &s.manaCost, 0.5f, 0.0f, 300.0f);
							ImGui::DragFloat("Cooldown (s)", &s.cooldownDuration, 0.05f, 0.0f, 60.0f);
							ImGui::ColorEdit4("Accent Color", &s.accentColor.x);

							if (i > 0 && ImGui::SmallButton("Up"))
							{
								std::swap(spellLoadout[i], spellLoadout[i - 1]);
								ImGui::TreePop();
								ImGui::PopID();
								break;
							}
							ImGui::SameLine();
							if (i + 1 < spellLoadout.size() && ImGui::SmallButton("Down"))
							{
								std::swap(spellLoadout[i], spellLoadout[i + 1]);
								ImGui::TreePop();
								ImGui::PopID();
								break;
							}
							ImGui::SameLine();
							if (ImGui::SmallButton("Delete"))
							{
								spellLoadout.erase(spellLoadout.begin() + static_cast<ptrdiff_t>(i));
								activeSpellIndex = spellLoadout.empty() ? 0 : std::clamp(activeSpellIndex, 0, static_cast<int>(spellLoadout.size() - 1));
								ImGui::TreePop();
								ImGui::PopID();
								break;
							}
							ImGui::TreePop();
						}
						ImGui::PopID();
					}
					ImGui::TreePop();
				}
			}
		}
#else
		void OnInspectorGUI(GameContext& /*gameContext*/) override {}
#endif

		std::string GetComponentName() const override { return "CombatBlackBoard"; }
	};
}
