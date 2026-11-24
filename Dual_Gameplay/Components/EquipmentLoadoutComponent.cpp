#include "pch.h"
#include "EquipmentLoadoutComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Components/CombatStateMachineComponent.h"
#include "../../External/Engine/Common/SkeletonProfile.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace HEIN
{
	// Ordered 1:1 with enum class HumanoidBone in SkeletonProfile.h for data-driven bone mapping and UI combos.
	static constexpr const char* kHumanoidBoneNames[] =
	{
		"Hips",
		"Spine",
		"Spine1",
		"Spine2",
		"Neck",
		"Head",
		"HeadTop",
		"LeftShoulder",
		"LeftArm",
		"LeftForeArm",
		"LeftHand",
		"RightShoulder",
		"RightArm",
		"RightForeArm",
		"RightHand",
		"LeftUpLeg",
		"LeftLeg",
		"LeftFoot",
		"LeftToe",
		"RightUpLeg",
		"RightLeg",
		"RightFoot",
		"RightToe"
	};
	static constexpr int kHumanoidBoneCount = static_cast<int>(sizeof(kHumanoidBoneNames) / sizeof(kHumanoidBoneNames[0]));

	static std::string ToLowerCopy(const std::string& value)
	{
		std::string lowered = value;
		for (char& ch : lowered)
		{
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return lowered;
	}

	static int ResolveHumanoidBoneIndex(const std::string& boneName)
	{
		const std::string low = ToLowerCopy(boneName);
		for (int i = 0; i < kHumanoidBoneCount; ++i)
		{
			if (ToLowerCopy(kHumanoidBoneNames[i]) == low)
			{
				return i;
			}
		}
		return static_cast<int>(HumanoidBone::Spine);
	}

	static const char* GetHumanoidBoneNameSafe(int boneIndex)
	{
		if (boneIndex >= 0 && boneIndex < kHumanoidBoneCount)
		{
			return kHumanoidBoneNames[boneIndex];
		}
		return "Spine";
	}

	static void BoneOffsetsFromJson(const nlohmann::json& j, const char* key, std::vector<BoneRotationOffset>& outOffsets)
	{
		outOffsets.clear();
		if (!j.contains(key) || !j[key].is_array()) return;
		for (const auto& item : j[key])
		{
			if (!item.is_object()) continue;
			BoneRotationOffset offset;
			offset.bone = static_cast<HumanoidBone>(ResolveHumanoidBoneIndex(item.value("Bone", std::string("RightHand"))));
			if (item.contains("RotationDeg") && item["RotationDeg"].is_array() && item["RotationDeg"].size() >= 3)
			{
				offset.rotationDeg = DirectX::SimpleMath::Vector3(
					item["RotationDeg"][0].get<float>(),
					item["RotationDeg"][1].get<float>(),
					item["RotationDeg"][2].get<float>()
				);
			}
			outOffsets.push_back(offset);
		}
	}

	static nlohmann::json BoneOffsetsToJson(const std::vector<BoneRotationOffset>& offsets)
	{
		nlohmann::json arr = nlohmann::json::array();
		for (const auto& offset : offsets)
		{
			nlohmann::json item;
			item["Bone"] = GetHumanoidBoneNameSafe(static_cast<int>(offset.bone));
			item["RotationDeg"] = { offset.rotationDeg.x, offset.rotationDeg.y, offset.rotationDeg.z };
			arr.push_back(item);
		}
		return arr;
	}

	static DirectX::SimpleMath::Vector3 FindBoneOffsetOrZero(
		const std::vector<BoneRotationOffset>& list,
		HumanoidBone bone
	)
	{
		for (const auto& item : list)
		{
			if (item.bone == bone) return item.rotationDeg;
		}
		return DirectX::SimpleMath::Vector3::Zero;
	}

	static bool ContainsBoneOffset(const std::vector<BoneRotationOffset>& list, HumanoidBone bone)
	{
		for (const auto& item : list)
		{
			if (item.bone == bone) return true;
		}
		return false;
	}

	// Blend per-bone local Euler offsets between locomotion speeds so Idle, Walk, and Run flow without pops.
	static std::vector<BoneRotationOffset> BlendBoneOffsetLists(
		const std::vector<BoneRotationOffset>& fromList,
		const std::vector<BoneRotationOffset>& toList,
		float alpha
	)
	{
		if (&fromList == &toList || fromList == toList) return fromList;
		if (alpha <= 0.001f) return fromList;
		if (alpha >= 0.999f) return toList;

		std::vector<BoneRotationOffset> result;
		result.reserve(fromList.size() + toList.size());
		for (const auto& item : fromList)
		{
			BoneRotationOffset blended;
			blended.bone = item.bone;
			blended.rotationDeg = DirectX::SimpleMath::Vector3::Lerp(
				item.rotationDeg,
				FindBoneOffsetOrZero(toList, item.bone),
				alpha
			);
			result.push_back(blended);
		}
		for (const auto& item : toList)
		{
			if (!ContainsBoneOffset(fromList, item.bone))
			{
				BoneRotationOffset blended;
				blended.bone = item.bone;
				blended.rotationDeg = DirectX::SimpleMath::Vector3::Lerp(
					DirectX::SimpleMath::Vector3::Zero,
					item.rotationDeg,
					alpha
				);
				result.push_back(blended);
			}
		}
		return result;
	}

	static LoadoutEntry LoadoutEntryFromJson(const nlohmann::json& j)
	{
		LoadoutEntry entry;
		entry.id = j.value("Id", std::string(""));
		entry.displayName = j.value("DisplayName", std::string(""));
		entry.iconStyle = j.value("IconStyle", std::string(""));
		entry.iconTexPath = j.value("IconTexPath", std::string(""));
		entry.keybindLabel = j.value("KeybindLabel", std::string(""));
		entry.targetStateName = j.value("TargetStateName", std::string(""));
		entry.animPrefix = j.value("AnimPrefix", std::string(""));
		entry.stancePoseClip = j.value("StancePoseClip", std::string(""));
		entry.stanceSplitBone = j.value("StanceSplitBone", std::string("Spine"));
		entry.stanceWeight = std::clamp(j.value("StanceWeight", 0.85f), 0.0f, 1.0f);
		entry.stanceAdditive = j.value("StanceAdditive", false);
		entry.walkStanceClip = j.value("WalkStanceClip", std::string(""));
		entry.walkStanceWeight = std::clamp(j.value("WalkStanceWeight", entry.stanceWeight), 0.0f, 1.0f);
		entry.walkRefSpeed = std::max(0.5f, j.value("WalkRefSpeed", 12.0f));
		entry.runStanceClip = j.value("RunStanceClip", std::string(""));
		entry.runStanceWeight = std::clamp(j.value("RunStanceWeight", entry.stanceWeight), 0.0f, 1.0f);
		entry.runOverlayClip = j.value("RunOverlayClip", std::string(""));
		entry.runOverlaySplitBone = j.value("RunOverlaySplitBone", std::string("Spine1"));
		entry.runOverlayWeight = std::clamp(j.value("RunOverlayWeight", 0.95f), 0.0f, 1.0f);
		entry.runSpeedThreshold = std::max(0.0f, j.value("RunSpeedThreshold", 26.0f));
		entry.runStanceWeightScale = std::clamp(j.value("RunStanceWeightScale", 0.0f), 0.0f, 1.0f);
		BoneOffsetsFromJson(j, "StanceBoneOffsets", entry.stanceBoneOffsets);
		BoneOffsetsFromJson(j, "WalkBoneOffsets", entry.walkBoneOffsets);
		BoneOffsetsFromJson(j, "RunBoneOffsets", entry.runBoneOffsets);
		entry.drawAnimClip = j.value("DrawAnimClip", std::string(""));
		entry.sheatheAnimClip = j.value("SheatheAnimClip", std::string(""));
		entry.drawSplitBone = j.value("DrawSplitBone", std::string("Spine"));
		entry.drawSocketSwapRatio = std::clamp(j.value("DrawSocketSwapRatio", 0.52f), 0.0f, 1.0f);
		entry.sheatheSocketSwapRatio = std::clamp(j.value("SheatheSocketSwapRatio", 0.48f), 0.0f, 1.0f);
		entry.attachedChildTag = j.value("AttachedChildTag", std::string(""));
		entry.equippedSocketName = j.value("EquippedSocketName", std::string("WeaponSocket"));
		entry.holsterSocketName = j.value("HolsterSocketName", std::string("HolsterSocket"));
		entry.hideWhenUnequipped = j.value("HideWhenUnequipped", false);
		entry.grantsGuardCapability = j.value("GrantsGuardCapability", false);
		entry.consumableType = static_cast<LoadoutConsumableType>(std::clamp(j.value("ConsumableType", 0), 0, 4));
		entry.restoreAmount = std::max(0.0f, j.value("RestoreAmount", 45.0f));
		entry.maxCharges = std::max(0, j.value("MaxCharges", 0));
		entry.currentCharges = std::clamp(j.value("CurrentCharges", entry.maxCharges), 0, std::max(entry.maxCharges, j.value("CurrentCharges", entry.maxCharges)));
		entry.manaCost = std::max(0.0f, j.value("ManaCost", 0.0f));
		entry.cooldownDuration = std::max(0.0f, j.value("CooldownDuration", 0.0f));
		entry.cooldownRemaining = 0.0f;
		if (j.contains("AccentColor") && j["AccentColor"].is_array() && j["AccentColor"].size() >= 4)
		{
			entry.accentColor = DirectX::SimpleMath::Vector4(
				j["AccentColor"][0].get<float>(),
				j["AccentColor"][1].get<float>(),
				j["AccentColor"][2].get<float>(),
				j["AccentColor"][3].get<float>()
			);
		}
		return entry;
	}

	static nlohmann::json LoadoutEntryToJson(const LoadoutEntry& entry)
	{
		nlohmann::json j;
		j["Id"] = entry.id;
		j["DisplayName"] = entry.displayName;
		j["IconStyle"] = entry.iconStyle;
		j["IconTexPath"] = entry.iconTexPath;
		j["KeybindLabel"] = entry.keybindLabel;
		j["TargetStateName"] = entry.targetStateName;
		j["AnimPrefix"] = entry.animPrefix;
		j["StancePoseClip"] = entry.stancePoseClip;
		j["StanceSplitBone"] = entry.stanceSplitBone;
		j["StanceWeight"] = entry.stanceWeight;
		j["StanceAdditive"] = entry.stanceAdditive;
		j["WalkStanceClip"] = entry.walkStanceClip;
		j["WalkStanceWeight"] = entry.walkStanceWeight;
		j["WalkRefSpeed"] = entry.walkRefSpeed;
		j["RunStanceClip"] = entry.runStanceClip;
		j["RunStanceWeight"] = entry.runStanceWeight;
		j["RunOverlayClip"] = entry.runOverlayClip;
		j["RunOverlaySplitBone"] = entry.runOverlaySplitBone;
		j["RunOverlayWeight"] = entry.runOverlayWeight;
		j["RunSpeedThreshold"] = entry.runSpeedThreshold;
		j["RunStanceWeightScale"] = entry.runStanceWeightScale;
		j["StanceBoneOffsets"] = BoneOffsetsToJson(entry.stanceBoneOffsets);
		j["WalkBoneOffsets"] = BoneOffsetsToJson(entry.walkBoneOffsets);
		j["RunBoneOffsets"] = BoneOffsetsToJson(entry.runBoneOffsets);
		j["DrawAnimClip"] = entry.drawAnimClip;
		j["SheatheAnimClip"] = entry.sheatheAnimClip;
		j["DrawSplitBone"] = entry.drawSplitBone;
		j["DrawSocketSwapRatio"] = entry.drawSocketSwapRatio;
		j["SheatheSocketSwapRatio"] = entry.sheatheSocketSwapRatio;
		j["AttachedChildTag"] = entry.attachedChildTag;
		j["EquippedSocketName"] = entry.equippedSocketName;
		j["HolsterSocketName"] = entry.holsterSocketName;
		j["HideWhenUnequipped"] = entry.hideWhenUnequipped;
		j["GrantsGuardCapability"] = entry.grantsGuardCapability;
		j["ConsumableType"] = static_cast<int>(entry.consumableType);
		j["RestoreAmount"] = entry.restoreAmount;
		j["MaxCharges"] = entry.maxCharges;
		j["CurrentCharges"] = entry.currentCharges;
		j["ManaCost"] = entry.manaCost;
		j["CooldownDuration"] = entry.cooldownDuration;
		j["AccentColor"] = { entry.accentColor.x, entry.accentColor.y, entry.accentColor.z, entry.accentColor.w };
		return j;
	}

	int EquipmentLoadoutComponent::MapHumanoidBoneName(const std::string& boneName)
	{
		return ResolveHumanoidBoneIndex(boneName);
	}

	const char* EquipmentLoadoutComponent::HumanoidBoneToName(int boneIndex)
	{
		return GetHumanoidBoneNameSafe(boneIndex);
	}

	EquipmentLoadoutComponent::EquipmentLoadoutComponent(Actor* owner, ActorManager* actorManager)
		: IComponent(owner)
		, m_actorManager(actorManager)
	{
	}

	void EquipmentLoadoutComponent::RefreshCachedComponents()
	{
		if (!m_owner) return;
		if (!m_blackboard) m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
		if (!m_model) m_model = m_owner->GetComponent<SkinnedModelComponent>();
		if (!m_stateMachine) m_stateMachine = m_owner->GetComponent<CombatStateMachineComponent>();
		if (!m_health) m_health = m_owner->GetComponent<HealthComponent>();
		if (m_blackboard && !m_hasCapturedDefaultGuard)
		{
			m_hasCapturedDefaultGuard = true;
			m_defaultGuardCapability = m_blackboard->hasGuardCapability;
		}
	}

	void EquipmentLoadoutComponent::MigrateLegacyBlackboardSpells()
	{
		if (!m_blackboard || m_blackboard->spellLoadout.empty()) return;
		LoadoutChannel& spells = GetOrCreateChannel("Spells");
		if (!spells.entries.empty()) return;

		for (size_t i = 0; i < m_blackboard->spellLoadout.size(); ++i)
		{
			const SpellSlotEntry& legacy = m_blackboard->spellLoadout[i];
			LoadoutEntry entry;
			entry.id = legacy.targetStateName.empty() ? ("Spell_" + std::to_string(i)) : legacy.targetStateName;
			entry.displayName = legacy.displayName;
			entry.iconStyle = legacy.iconStyle;
			entry.iconTexPath = legacy.iconTexPath;
			entry.keybindLabel = legacy.keybindLabel;
			entry.targetStateName = legacy.targetStateName;
			entry.manaCost = legacy.manaCost;
			entry.cooldownDuration = legacy.cooldownDuration;
			entry.cooldownRemaining = legacy.cooldownRemaining;
			entry.consumableType = LoadoutConsumableType::TriggerCombatState;
			entry.accentColor = legacy.accentColor;
			spells.entries.push_back(std::move(entry));
		}
		if (!spells.entries.empty())
		{
			spells.activeIndex = std::clamp(m_blackboard->activeSpellIndex, 0, static_cast<int>(spells.entries.size()) - 1);
		}
	}

	void EquipmentLoadoutComponent::Start()
	{
		RefreshCachedComponents();
		MigrateLegacyBlackboardSpells();

		for (auto& ch : m_channels)
		{
			if (ch.entries.empty())
			{
				ch.activeIndex = 0;
			}
			else
			{
				ch.activeIndex = std::clamp(ch.activeIndex, 0, static_cast<int>(ch.entries.size()) - 1);
			}
		}
		SyncEquippedVisuals(true);
	}

	bool EquipmentLoadoutComponent::IsCombatBusyOrRestricted() const
	{
		if (m_health && m_health->isDead()) return true;
		if (m_stateMachine && (m_stateMachine->IsAttacking() || m_stateMachine->IsBlocking()))
		{
			return true;
		}
		if (m_blackboard)
		{
			const CombatStance s = m_blackboard->currentStance;
			if (m_blackboard->isAttacking ||
				s == CombatStance::Dodging ||
				s == CombatStance::Blocking ||
				s == CombatStance::Staggered ||
				s == CombatStance::AttackWindup ||
				s == CombatStance::AttackRelese ||
				s == CombatStance::AttackRecovery)
			{
				return true;
			}
		}
		return false;
	}

	void EquipmentLoadoutComponent::TriggerAlertFlash(const std::string& channelKey, float duration)
	{
		m_alertChannelKey = channelKey;
		m_alertFlashTimer = std::max(m_alertFlashTimer, duration);
	}

	void EquipmentLoadoutComponent::UpdateChildAttachment(const LoadoutEntry& entry, bool toHandSocket)
	{
		if (!m_owner || !m_actorManager || entry.attachedChildTag.empty()) return;

		const std::wstring targetTag = StringUtils::ToWString(entry.attachedChildTag);
		for (ActorID childID : m_owner->GetChildren())
		{
			Actor* child = m_actorManager->GetActor(childID);
			if (!child) continue;
			if (_wcsicmp(child->GetTag().c_str(), targetTag.c_str()) != 0) continue;

			if (toHandSocket)
			{
				child->SetVisible(true);
				if (auto* attach = child->GetComponent<SocketAttachmentComponent>())
				{
					const std::string& sock = entry.equippedSocketName.empty() ? std::string("WeaponSocket") : entry.equippedSocketName;
					attach->Initialize(m_owner->GetID(), StringUtils::ToWString(sock));
				}
			}
			else
			{
				if (entry.hideWhenUnequipped)
				{
					child->SetVisible(false);
				}
				else if (!entry.holsterSocketName.empty())
				{
					child->SetVisible(true);
					if (auto* attach = child->GetComponent<SocketAttachmentComponent>())
					{
						attach->Initialize(m_owner->GetID(), StringUtils::ToWString(entry.holsterSocketName));
					}
				}
				else
				{
					child->SetVisible(false);
				}
			}
		}
	}

	void EquipmentLoadoutComponent::ApplyEntryVisualsImmediate(const LoadoutEntry* activeEntry)
	{
		RefreshCachedComponents();

		// Synchronize child socket state across hand channels without leaving non-selected props stuck in hand.
		const LoadoutEntry* rightActive = GetActiveEntry("RightHand");
		const LoadoutEntry* leftActive = GetActiveEntry("LeftHand");

		auto SyncChannelProps = [&](const std::string& key, const LoadoutEntry* selected)
		{
			const LoadoutChannel* ch = FindChannel(key);
			if (!ch) return;
			for (const auto& candidate : ch->entries)
			{
				if (candidate.attachedChildTag.empty()) continue;
				const bool isSelectedTag = (selected != nullptr &&
					!selected->attachedChildTag.empty() &&
					_stricmp(selected->attachedChildTag.c_str(), candidate.attachedChildTag.c_str()) == 0);
				if (!isSelectedTag)
				{
					UpdateChildAttachment(candidate, false);
				}
			}
			if (selected && !selected->attachedChildTag.empty())
			{
				UpdateChildAttachment(*selected, true);
			}
		};

		SyncChannelProps("RightHand", rightActive);
		SyncChannelProps("LeftHand", leftActive);

		const LoadoutEntry* visualEntry = activeEntry ? activeEntry : (rightActive ? rightActive : leftActive);
		if (m_model)
		{
			m_model->SetAnimPrefix(visualEntry ? visualEntry->animPrefix : "");
		}

		// Only drive guard capability dynamically when at least one hand channel is configured.
		const LoadoutChannel* rightCh = FindChannel("RightHand");
		const LoadoutChannel* leftCh = FindChannel("LeftHand");
		const bool hasHandChannels = (rightCh && !rightCh->entries.empty()) || (leftCh && !leftCh->entries.empty());
		if (m_blackboard)
		{
			if (hasHandChannels)
			{
				m_blackboard->hasGuardCapability =
					(rightActive && rightActive->grantsGuardCapability) ||
					(leftActive && leftActive->grantsGuardCapability);
			}
			else if (m_hasCapturedDefaultGuard)
			{
				m_blackboard->hasGuardCapability = m_defaultGuardCapability;
			}
		}

		UpdateStanceAndSwapLayers();
	}

	void EquipmentLoadoutComponent::StartDrawPhase(const LoadoutChannel& channel, int targetIdx)
	{
		if (targetIdx < 0 || targetIdx >= static_cast<int>(channel.entries.size()))
		{
			m_swapPhase = SwapPhase::Idle;
			m_swapSocketSwapped = false;
			ApplyEntryVisualsImmediate(nullptr);
			return;
		}

		const LoadoutEntry& nextEntry = channel.entries[targetIdx];
		if (!nextEntry.drawAnimClip.empty() && m_model && m_model->HasAnimation(nextEntry.drawAnimClip))
		{
			m_swapPhase = SwapPhase::Drawing;
			m_swapChannelKey = channel.key;
			m_swapTargetIndex = targetIdx;
			m_swapSocketSwapped = false;
			m_visualActiveChannelKey = channel.key;
			m_model->ClearPoseLayer("WeaponStance", 0.10f);
			m_model->ClearPoseLayer("WeaponRunOverlay", 0.10f);
			m_model->SetPoseLayer(
				"WeaponSwap",
				nextEntry.drawAnimClip,
				1.0f,
				0.10f,
				false,
				static_cast<HumanoidBone>(MapHumanoidBoneName(nextEntry.drawSplitBone)),
				20,
				false,
				true
			);
			return;
		}

		// Instant equip fallback when no draw animation exists for the target entry.
		m_swapPhase = SwapPhase::Idle;
		m_swapSocketSwapped = false;
		m_visualActiveChannelKey = channel.key;
		ApplyEntryVisualsImmediate(&nextEntry);
	}

	void EquipmentLoadoutComponent::FinalizePendingSwapImmediate()
	{
		if (m_swapPhase == SwapPhase::Idle) return;

		if (const LoadoutChannel* ch = FindChannel(m_swapChannelKey))
		{
			if (m_swapFromIndex >= 0 && m_swapFromIndex < static_cast<int>(ch->entries.size()))
			{
				const LoadoutEntry& fromEntry = ch->entries[m_swapFromIndex];
				const LoadoutEntry* toEntry = (m_swapTargetIndex >= 0 && m_swapTargetIndex < static_cast<int>(ch->entries.size()))
					? &ch->entries[m_swapTargetIndex]
					: nullptr;
				if (!toEntry || _stricmp(fromEntry.attachedChildTag.c_str(), toEntry->attachedChildTag.c_str()) != 0)
				{
					UpdateChildAttachment(fromEntry, false);
				}
			}
			if (m_swapTargetIndex >= 0 && m_swapTargetIndex < static_cast<int>(ch->entries.size()))
			{
				UpdateChildAttachment(ch->entries[m_swapTargetIndex], true);
			}
		}

		if (m_model)
		{
			m_model->ClearPoseLayer("WeaponSwap", 0.08f);
			m_model->ClearPoseLayer("WeaponRunOverlay", 0.08f);
		}
		m_swapPhase = SwapPhase::Idle;
		m_swapFromIndex = -1;
		m_swapTargetIndex = -1;
		m_swapSocketSwapped = false;
		SyncEquippedVisuals(true);
	}

	void EquipmentLoadoutComponent::UpdateStanceAndSwapLayers(bool snapImmediate, float deltaTime)
	{
		if (!m_model) return;

		const LoadoutEntry* activeEntry = GetActiveEntry(m_visualActiveChannelKey);
		if (!activeEntry) activeEntry = GetActiveEntry("RightHand");
		if (!activeEntry) activeEntry = GetActiveEntry("LeftHand");

		if (!activeEntry)
		{
			const float clearBlend = snapImmediate ? 0.0f : 0.16f;
			m_model->ClearPoseLayer("WeaponStance", clearBlend);
			m_model->ClearPoseLayer("WeaponRunOverlay", clearBlend);
			return;
		}

		const bool combatBlocked = (m_swapPhase != SwapPhase::Idle || IsCombatBusyOrRestricted());

		// Resolve target Idle -> Walk -> Run blend factors from editor preview override or live locomotion velocity.
		float targetWalk = 0.0f;
		float targetRun = 0.0f;
		if (m_stancePreviewMode == StancePreviewMode::Walk)
		{
			targetWalk = 1.0f;
		}
		else if (m_stancePreviewMode == StancePreviewMode::Run)
		{
			targetWalk = 1.0f;
			targetRun = 1.0f;
		}
		else if (m_stancePreviewMode == StancePreviewMode::Auto && m_blackboard && m_blackboard->isGrounded)
		{
			const bool hasMoveIntent = (m_blackboard->moveIntent.LengthSquared() > 0.01f);
			const float horizSpeed = std::sqrt(
				m_blackboard->currentVelocity.x * m_blackboard->currentVelocity.x +
				m_blackboard->currentVelocity.z * m_blackboard->currentVelocity.z
			);
			const float walkRef = std::max(0.5f, activeEntry->walkRefSpeed);
			const float runThresh = std::max(walkRef + 1.0f, activeEntry->runSpeedThreshold);
			const bool activeSprint = m_blackboard->isSprinting && hasMoveIntent && m_blackboard->HasAvailableStamina();

			targetWalk = (hasMoveIntent || horizSpeed > 1.0f) ? std::clamp(horizSpeed / walkRef, 0.0f, 1.0f) : 0.0f;
			targetRun = activeSprint
				? 1.0f
				: (hasMoveIntent ? std::clamp((horizSpeed - walkRef) / (runThresh - walkRef), 0.0f, 1.0f) : 0.0f);
		}

		if (snapImmediate || deltaTime <= 0.0f || m_stancePreviewMode != StancePreviewMode::Auto)
		{
			m_smoothedWalkAlpha = targetWalk;
			m_smoothedRunAlpha = targetRun;
		}
		else
		{
			const float smoothAlpha = 1.0f - std::exp(-10.0f * deltaTime);
			m_smoothedWalkAlpha += (targetWalk - m_smoothedWalkAlpha) * smoothAlpha;
			m_smoothedRunAlpha += (targetRun - m_smoothedRunAlpha) * smoothAlpha;
		}

		const bool canOverlayRun = !combatBlocked &&
			(targetRun >= 0.5f) &&
			!activeEntry->runOverlayClip.empty() &&
			m_model->HasAnimation(activeEntry->runOverlayClip);

		if (canOverlayRun && activeEntry->runOverlayWeight > 0.001f)
		{
			m_model->SetPoseLayer(
				"WeaponRunOverlay",
				activeEntry->runOverlayClip,
				activeEntry->runOverlayWeight,
				snapImmediate ? 0.0f : 0.15f,
				true,
				static_cast<HumanoidBone>(MapHumanoidBoneName(activeEntry->runOverlaySplitBone)),
				15,
				false,
				false
			);
			m_model->SetPoseLayerBoneOffsets("WeaponRunOverlay", activeEntry->runBoneOffsets);
		}
		else
		{
			m_model->ClearPoseLayer("WeaponRunOverlay", snapImmediate ? 0.0f : 0.16f);
		}

		// Select optional per-state stance clip override and smoothly interpolate weights and bone offsets across Idle -> Walk -> Run.
		const std::string& idleClip = activeEntry->stancePoseClip;
		const std::string& walkClip = (!activeEntry->walkStanceClip.empty() && m_model->HasAnimation(activeEntry->walkStanceClip))
			? activeEntry->walkStanceClip
			: idleClip;
		const std::string& runClip = (!activeEntry->runStanceClip.empty() && m_model->HasAnimation(activeEntry->runStanceClip))
			? activeEntry->runStanceClip
			: walkClip;
		const std::string& selectedClip = (m_smoothedRunAlpha >= 0.5f)
			? runClip
			: ((m_smoothedWalkAlpha >= 0.5f) ? walkClip : idleClip);

		const float idleToWalkW = activeEntry->stanceWeight + (activeEntry->walkStanceWeight - activeEntry->stanceWeight) * m_smoothedWalkAlpha;
		const float blendedStateW = idleToWalkW + (activeEntry->runStanceWeight - idleToWalkW) * m_smoothedRunAlpha;
		const float stanceScale = canOverlayRun ? activeEntry->runStanceWeightScale : 1.0f;
		const bool hasValidStanceClip = !selectedClip.empty() && m_model->HasAnimation(selectedClip);
		const float desiredWeight = (combatBlocked || !hasValidStanceClip)
			? 0.0f
			: (blendedStateW * stanceScale);

		if (desiredWeight <= 0.001f)
		{
			const float clearTime = snapImmediate ? 0.0f : (combatBlocked ? 0.10f : 0.15f);
			m_model->ClearPoseLayer("WeaponStance", clearTime);
		}
		else
		{
			const auto& idleOffsets = activeEntry->stanceBoneOffsets;
			const auto& walkOffsets = activeEntry->walkBoneOffsets.empty() ? idleOffsets : activeEntry->walkBoneOffsets;
			const auto& runOffsets = activeEntry->runBoneOffsets.empty() ? walkOffsets : activeEntry->runBoneOffsets;
			const std::vector<BoneRotationOffset> idleWalkOffsets = BlendBoneOffsetLists(idleOffsets, walkOffsets, m_smoothedWalkAlpha);
			const std::vector<BoneRotationOffset> finalOffsets = BlendBoneOffsetLists(idleWalkOffsets, runOffsets, m_smoothedRunAlpha);

			m_model->SetPoseLayer(
				"WeaponStance",
				selectedClip,
				desiredWeight,
				snapImmediate ? 0.0f : 0.18f,
				true,
				static_cast<HumanoidBone>(MapHumanoidBoneName(activeEntry->stanceSplitBone)),
				10,
				activeEntry->stanceAdditive,
				false
			);
			m_model->SetPoseLayerBoneOffsets("WeaponStance", finalOffsets);
		}
	}

	void EquipmentLoadoutComponent::Update(float deltaTime)
	{
		RefreshCachedComponents();

		if (m_alertFlashTimer > 0.0f)
		{
			m_alertFlashTimer = std::max(0.0f, m_alertFlashTimer - deltaTime);
			if (m_alertFlashTimer <= 0.0f)
			{
				m_alertChannelKey.clear();
			}
		}

		for (auto& ch : m_channels)
		{
			for (auto& entry : ch.entries)
			{
				if (entry.cooldownRemaining > 0.0f)
				{
					entry.cooldownRemaining = std::max(0.0f, entry.cooldownRemaining - deltaTime);
				}
			}
		}

		// Sync legacy SpellLoadout active index if this actor uses CombatBlackBoard spells alongside EquipmentLoadout.
		if (m_blackboard)
		{
			if (const LoadoutChannel* sp = FindChannel("Spells"))
			{
				m_blackboard->activeSpellIndex = sp->activeIndex;
			}
		}

		if (m_swapPhase != SwapPhase::Idle && m_model)
		{
			if (IsCombatBusyOrRestricted())
			{
				FinalizePendingSwapImmediate();
				return;
			}

			const LoadoutChannel* ch = FindChannel(m_swapChannelKey);
			if (!ch)
			{
				FinalizePendingSwapImmediate();
				return;
			}

			const float normT = m_model->GetPoseLayerNormalizedTime("WeaponSwap");
			const bool finished = m_model->IsPoseLayerFinished("WeaponSwap");

			if (m_swapPhase == SwapPhase::Sheathing)
			{
				if (m_swapFromIndex >= 0 && m_swapFromIndex < static_cast<int>(ch->entries.size()))
				{
					const LoadoutEntry& fromEntry = ch->entries[m_swapFromIndex];
					if (!m_swapSocketSwapped && normT >= fromEntry.sheatheSocketSwapRatio)
					{
						UpdateChildAttachment(fromEntry, false);
						m_swapSocketSwapped = true;
					}
					if (finished)
					{
						if (!m_swapSocketSwapped)
						{
							UpdateChildAttachment(fromEntry, false);
						}
						m_model->ClearPoseLayer("WeaponSwap", 0.10f);
						StartDrawPhase(*ch, m_swapTargetIndex);
					}
				}
				else
				{
					m_model->ClearPoseLayer("WeaponSwap", 0.10f);
					StartDrawPhase(*ch, m_swapTargetIndex);
				}
			}
			else if (m_swapPhase == SwapPhase::Drawing)
			{
				if (m_swapTargetIndex >= 0 && m_swapTargetIndex < static_cast<int>(ch->entries.size()))
				{
					const LoadoutEntry& toEntry = ch->entries[m_swapTargetIndex];
					if (!m_swapSocketSwapped && normT >= toEntry.drawSocketSwapRatio)
					{
						UpdateChildAttachment(toEntry, true);
						m_swapSocketSwapped = true;
					}
					if (finished)
					{
						if (!m_swapSocketSwapped)
						{
							UpdateChildAttachment(toEntry, true);
						}
						m_model->ClearPoseLayer("WeaponSwap", 0.12f);
						m_swapPhase = SwapPhase::Idle;
						m_swapFromIndex = -1;
						m_swapTargetIndex = -1;
						m_swapSocketSwapped = false;
						ApplyEntryVisualsImmediate(&toEntry);
					}
				}
				else
				{
					FinalizePendingSwapImmediate();
				}
			}
		}

		UpdateStanceAndSwapLayers(false, deltaTime);
	}

	LoadoutChannel* EquipmentLoadoutComponent::FindChannelMutable(const std::string& channelKey)
	{
		for (auto& ch : m_channels)
		{
			if (ch.key == channelKey) return &ch;
		}
		return nullptr;
	}

	const LoadoutChannel* EquipmentLoadoutComponent::FindChannel(const std::string& channelKey) const
	{
		for (const auto& ch : m_channels)
		{
			if (ch.key == channelKey) return &ch;
		}
		return nullptr;
	}

	LoadoutChannel& EquipmentLoadoutComponent::GetOrCreateChannel(const std::string& channelKey)
	{
		if (LoadoutChannel* existing = FindChannelMutable(channelKey))
		{
			return *existing;
		}
		LoadoutChannel created;
		created.key = channelKey;
		m_channels.push_back(std::move(created));
		return m_channels.back();
	}

	const LoadoutEntry* EquipmentLoadoutComponent::GetActiveEntry(const std::string& channelKey) const
	{
		const LoadoutChannel* ch = FindChannel(channelKey);
		if (!ch || ch->entries.empty()) return nullptr;
		const int idx = std::clamp(ch->activeIndex, 0, static_cast<int>(ch->entries.size()) - 1);
		return &ch->entries[idx];
	}

	int EquipmentLoadoutComponent::GetActiveIndex(const std::string& channelKey) const
	{
		const LoadoutChannel* ch = FindChannel(channelKey);
		if (!ch || ch->entries.empty()) return 0;
		return std::clamp(ch->activeIndex, 0, static_cast<int>(ch->entries.size()) - 1);
	}

	void EquipmentLoadoutComponent::SelectChannelIndex(const std::string& channelKey, int index)
	{
		LoadoutChannel* ch = FindChannelMutable(channelKey);
		if (!ch || ch->entries.empty()) return;

		const int count = static_cast<int>(ch->entries.size());
		const int wrapped = ((index % count) + count) % count;
		if (wrapped == ch->activeIndex && m_swapPhase == SwapPhase::Idle) return;

		RefreshCachedComponents();
		const int prevIdx = std::clamp(ch->activeIndex, 0, count - 1);
		const LoadoutEntry& fromEntry = ch->entries[prevIdx];
		const LoadoutEntry& toEntry = ch->entries[wrapped];
		ch->activeIndex = wrapped;

		if (channelKey == "Spells" && m_blackboard)
		{
			m_blackboard->activeSpellIndex = wrapped;
		}

		// Trigger timed Draw/Sheathe only when this entry drives a physical weapon prop, stance pose, or prefix.
		const bool drivesEquipment =
			!fromEntry.attachedChildTag.empty() || !toEntry.attachedChildTag.empty() ||
			!fromEntry.stancePoseClip.empty() || !toEntry.stancePoseClip.empty() ||
			!fromEntry.sheatheAnimClip.empty() || !toEntry.drawAnimClip.empty() ||
			!fromEntry.animPrefix.empty() || !toEntry.animPrefix.empty();
		if (!drivesEquipment) return;

		m_visualActiveChannelKey = channelKey;

		// Redirect seamlessly if cycling again mid-swap.
		if (m_swapPhase == SwapPhase::Sheathing && m_swapChannelKey == channelKey)
		{
			m_swapTargetIndex = wrapped;
			return;
		}
		if (m_swapPhase != SwapPhase::Idle)
		{
			FinalizePendingSwapImmediate();
		}

		const bool samePropAndSocket =
			!fromEntry.attachedChildTag.empty() &&
			_stricmp(fromEntry.attachedChildTag.c_str(), toEntry.attachedChildTag.c_str()) == 0 &&
			_stricmp(fromEntry.equippedSocketName.c_str(), toEntry.equippedSocketName.c_str()) == 0;
		if (samePropAndSocket || IsCombatBusyOrRestricted())
		{
			ApplyEntryVisualsImmediate(&toEntry);
			return;
		}

		if (!fromEntry.attachedChildTag.empty() &&
			!fromEntry.sheatheAnimClip.empty() &&
			m_model && m_model->HasAnimation(fromEntry.sheatheAnimClip))
		{
			m_swapPhase = SwapPhase::Sheathing;
			m_swapChannelKey = channelKey;
			m_swapFromIndex = prevIdx;
			m_swapTargetIndex = wrapped;
			m_swapSocketSwapped = false;
			m_model->ClearPoseLayer("WeaponStance", 0.10f);
			m_model->ClearPoseLayer("WeaponRunOverlay", 0.10f);
			m_model->SetPoseLayer(
				"WeaponSwap",
				fromEntry.sheatheAnimClip,
				1.0f,
				0.10f,
				false,
				static_cast<HumanoidBone>(MapHumanoidBoneName(fromEntry.drawSplitBone)),
				20,
				false,
				true
			);
			return;
		}

		if (!fromEntry.attachedChildTag.empty())
		{
			UpdateChildAttachment(fromEntry, false);
		}
		m_swapFromIndex = prevIdx;
		StartDrawPhase(*ch, wrapped);
	}

	void EquipmentLoadoutComponent::CycleChannel(const std::string& channelKey, int step)
	{
		const LoadoutChannel* ch = FindChannel(channelKey);
		if (!ch || ch->entries.empty()) return;
		SelectChannelIndex(channelKey, ch->activeIndex + step);
	}

	void EquipmentLoadoutComponent::ResetChannelToFirst(const std::string& channelKey)
	{
		SelectChannelIndex(channelKey, 0);
	}

	bool EquipmentLoadoutComponent::ActivateChannel(const std::string& channelKey)
	{
		RefreshCachedComponents();
		LoadoutChannel* ch = FindChannelMutable(channelKey);
		if (!ch || ch->entries.empty()) return false;

		const int idx = std::clamp(ch->activeIndex, 0, static_cast<int>(ch->entries.size()) - 1);
		LoadoutEntry& entry = ch->entries[idx];

		if (entry.cooldownRemaining > 0.001f)
		{
			TriggerAlertFlash(channelKey);
			return false;
		}
		if (entry.maxCharges > 0 && entry.currentCharges <= 0)
		{
			TriggerAlertFlash(channelKey);
			return false;
		}

		bool activated = false;
		switch (entry.consumableType)
		{
		case LoadoutConsumableType::HealHP:
			if (m_health && !m_health->isDead())
			{
				const float nextHp = std::min(m_health->GetMaxHealth(), m_health->GetCurrentHealth() + entry.restoreAmount);
				m_health->SetCurrentHealth(nextHp);
				if (m_blackboard) m_blackboard->currentHealth = nextHp;
				activated = true;
			}
			break;
		case LoadoutConsumableType::RestoreMana:
			if (m_blackboard)
			{
				m_blackboard->currentMana = std::min(m_blackboard->maxMana, m_blackboard->currentMana + entry.restoreAmount);
				activated = true;
			}
			break;
		case LoadoutConsumableType::RestoreStamina:
			if (m_blackboard)
			{
				m_blackboard->currentStamina = std::min(m_blackboard->maxStamina, m_blackboard->currentStamina + entry.restoreAmount);
				activated = true;
			}
			break;
		case LoadoutConsumableType::TriggerCombatState:
			if (m_stateMachine && !entry.targetStateName.empty())
			{
				if (entry.manaCost > 0.0f && m_blackboard && m_blackboard->useMana && !m_blackboard->HasAvailableMana(entry.manaCost))
				{
					TriggerAlertFlash(channelKey);
					return false;
				}
				if (entry.manaCost > 0.0f && m_blackboard && m_blackboard->useMana)
				{
					m_blackboard->ConsumeMana(entry.manaCost);
				}
				m_stateMachine->ChangeState(entry.targetStateName, 0.15f);
				activated = true;
			}
			break;
		case LoadoutConsumableType::None:
		default:
			break;
		}

		if (!activated) return false;

		if (entry.maxCharges > 0)
		{
			entry.currentCharges = std::max(0, entry.currentCharges - 1);
		}
		if (entry.cooldownDuration > 0.0f)
		{
			entry.cooldownRemaining = entry.cooldownDuration;
		}
		if (m_owner)
		{
			if (auto* soundComp = m_owner->GetComponent<SoundComponent>())
			{
				soundComp->PlayCueOrFallbackPath("Flask", AudioBus::CombatSFX, 0.85f);
			}
		}
		return true;
	}

	bool EquipmentLoadoutComponent::ResolveAttackStateOverride(const std::string& eventName, std::string& inOutTargetState) const
	{
		if (eventName != "OnAttack" && eventName != "OnForwardAttack" && eventName != "OnBackAttack")
		{
			return false;
		}
		const LoadoutEntry* spell = GetActiveEntry("Spells");
		if (spell && !spell->targetStateName.empty())
		{
			inOutTargetState = spell->targetStateName;
			return true;
		}
		return false;
	}

	void EquipmentLoadoutComponent::TriggerCooldownByState(const std::string& stateName)
	{
		if (stateName.empty()) return;
		for (auto& ch : m_channels)
		{
			for (auto& entry : ch.entries)
			{
				if (entry.targetStateName == stateName && entry.cooldownDuration > 0.0f)
				{
					entry.cooldownRemaining = entry.cooldownDuration;
				}
			}
		}
	}

	bool EquipmentLoadoutComponent::IsStateOnCooldown(const std::string& stateName) const
	{
		if (stateName.empty()) return false;
		for (const auto& ch : m_channels)
		{
			for (const auto& entry : ch.entries)
			{
				if (entry.targetStateName == stateName && entry.cooldownDuration > 0.0f && entry.cooldownRemaining > 0.001f)
				{
					return true;
				}
			}
		}
		return false;
	}

	void EquipmentLoadoutComponent::SyncEquippedVisuals(bool instant)
	{
		RefreshCachedComponents();
		if (instant && m_model)
		{
			m_model->ClearPoseLayer("WeaponRunOverlay", 0.0f);
		}
		if (instant && m_swapPhase != SwapPhase::Idle)
		{
			if (m_model) m_model->ClearPoseLayer("WeaponSwap", 0.0f);
			m_swapPhase = SwapPhase::Idle;
			m_swapFromIndex = -1;
			m_swapTargetIndex = -1;
			m_swapSocketSwapped = false;
		}
		ApplyEntryVisualsImmediate(GetActiveEntry(m_visualActiveChannelKey));
	}

	void EquipmentLoadoutComponent::ResetRuntimeState()
	{
		for (auto& ch : m_channels)
		{
			for (auto& entry : ch.entries)
			{
				entry.cooldownRemaining = 0.0f;
				if (entry.maxCharges > 0)
				{
					entry.currentCharges = entry.maxCharges;
				}
			}
		}
		m_alertFlashTimer = 0.0f;
		m_alertChannelKey.clear();
		m_smoothedWalkAlpha = 0.0f;
		m_smoothedRunAlpha = 0.0f;
		SyncEquippedVisuals(true);
	}

	nlohmann::json EquipmentLoadoutComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["VisualActiveChannelKey"] = m_visualActiveChannelKey;
		nlohmann::json channelsArr = nlohmann::json::array();
		for (const auto& ch : m_channels)
		{
			nlohmann::json cj;
			cj["Key"] = ch.key;
			cj["ActiveIndex"] = ch.activeIndex;
			nlohmann::json entriesArr = nlohmann::json::array();
			for (const auto& entry : ch.entries)
			{
				entriesArr.push_back(LoadoutEntryToJson(entry));
			}
			cj["Entries"] = entriesArr;
			channelsArr.push_back(cj);
		}
		data["Channels"] = channelsArr;
		return data;
	}

	void EquipmentLoadoutComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		m_channels.clear();
		m_swapPhase = SwapPhase::Idle;
		m_swapFromIndex = -1;
		m_swapTargetIndex = -1;
		m_swapSocketSwapped = false;
		m_visualActiveChannelKey = data.value("VisualActiveChannelKey", std::string("RightHand"));

		if (data.contains("Channels") && data["Channels"].is_array())
		{
			for (const auto& cj : data["Channels"])
			{
				LoadoutChannel ch;
				ch.key = cj.value("Key", std::string("Default"));
				if (cj.contains("Entries") && cj["Entries"].is_array())
				{
					for (const auto& ej : cj["Entries"])
					{
						ch.entries.push_back(LoadoutEntryFromJson(ej));
					}
				}
				ch.activeIndex = ch.entries.empty()
					? 0
					: std::clamp(cj.value("ActiveIndex", 0), 0, static_cast<int>(ch.entries.size()) - 1);
				m_channels.push_back(std::move(ch));
			}
		}
	}

#if HEIN_WITH_EDITOR
	void EquipmentLoadoutComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (!ImGui::CollapsingHeader("Equipment Loadout Component", ImGuiTreeNodeFlags_DefaultOpen)) return;

		RefreshCachedComponents();
		bool poseEdited = false;

		static char newChannelBuf[64] = "";
		ImGui::SetNextItemWidth(160.0f);
		ImGui::InputText("##NewChannelKey", newChannelBuf, sizeof(newChannelBuf));
		ImGui::SameLine();
		if (ImGui::SmallButton("+ Add Channel") && newChannelBuf[0] != '\0')
		{
			GetOrCreateChannel(newChannelBuf);
			newChannelBuf[0] = '\0';
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Sync Visuals"))
		{
			SyncEquippedVisuals(true);
			poseEdited = true;
		}
		int previewMode = static_cast<int>(m_stancePreviewMode);
		const char* previewModes[] = { "Auto (Gameplay)", "Idle", "Walk", "Run" };
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::Combo("Preview Stance Pose", &previewMode, previewModes, 4))
		{
			m_stancePreviewMode = static_cast<StancePreviewMode>(std::clamp(previewMode, 0, 3));
			poseEdited = true;
		}

		auto EditBoneCombo = [&](const char* label, std::string& boneName) -> bool
		{
			int currentIdx = ResolveHumanoidBoneIndex(boneName);
			if (ImGui::Combo(label, &currentIdx, kHumanoidBoneNames, kHumanoidBoneCount))
			{
				boneName = GetHumanoidBoneNameSafe(currentIdx);
				return true;
			}
			return false;
		};

		auto EditBoneOffsetsSection = [&](
			const char* sectionLabel,
			std::vector<BoneRotationOffset>& offsets,
			const char* copyLabelA = nullptr,
			const std::vector<BoneRotationOffset>* copySourceA = nullptr,
			const char* copyLabelB = nullptr,
			const std::vector<BoneRotationOffset>* copySourceB = nullptr
		) -> bool
		{
			bool changed = false;
			ImGui::PushID(sectionLabel);
			if (ImGui::TreeNode(sectionLabel))
			{
				if (ImGui::SmallButton("+ Add Bone Offset"))
				{
					BoneRotationOffset added;
					added.bone = HumanoidBone::RightHand;
					offsets.push_back(added);
					changed = true;
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("+ Right Arm Chain"))
				{
					const HumanoidBone chain[] =
					{
						HumanoidBone::RightShoulder,
						HumanoidBone::RightArm,
						HumanoidBone::RightForeArm,
						HumanoidBone::RightHand
					};
					for (HumanoidBone targetBone : chain)
					{
						bool exists = false;
						for (const auto& existing : offsets)
						{
							if (existing.bone == targetBone)
							{
								exists = true;
								break;
							}
						}
						if (!exists)
						{
							BoneRotationOffset added;
							added.bone = targetBone;
							offsets.push_back(added);
							changed = true;
						}
					}
				}
				if (copyLabelA && copySourceA)
				{
					ImGui::SameLine();
					if (ImGui::SmallButton(copyLabelA))
					{
						offsets = *copySourceA;
						changed = true;
					}
				}
				if (copyLabelB && copySourceB)
				{
					ImGui::SameLine();
					if (ImGui::SmallButton(copyLabelB))
					{
						offsets = *copySourceB;
						changed = true;
					}
				}

				int removeOffsetIdx = -1;
				for (size_t oi = 0; oi < offsets.size(); ++oi)
				{
					BoneRotationOffset& off = offsets[oi];
					ImGui::PushID(static_cast<int>(oi));
					int bIdx = static_cast<int>(off.bone);
					ImGui::SetNextItemWidth(125.0f);
					if (ImGui::Combo("##Bone", &bIdx, kHumanoidBoneNames, kHumanoidBoneCount))
					{
						off.bone = static_cast<HumanoidBone>(bIdx);
						changed = true;
					}
					ImGui::SameLine();
					ImGui::SetNextItemWidth(190.0f);
					if (ImGui::DragFloat3("##Deg", &off.rotationDeg.x, 0.5f, -180.0f, 180.0f, "%.1f deg"))
					{
						changed = true;
					}
					ImGui::SameLine();
					if (ImGui::SmallButton("Zero"))
					{
						off.rotationDeg = DirectX::SimpleMath::Vector3::Zero;
						changed = true;
					}
					ImGui::SameLine();
					if (ImGui::SmallButton("X"))
					{
						removeOffsetIdx = static_cast<int>(oi);
					}
					ImGui::PopID();
				}
				if (removeOffsetIdx >= 0)
				{
					offsets.erase(offsets.begin() + removeOffsetIdx);
					changed = true;
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
			return changed;
		};

		for (size_t ci = 0; ci < m_channels.size(); ++ci)
		{
			LoadoutChannel& ch = m_channels[ci];
			ImGui::PushID(static_cast<int>(ci));
			char headerBuf[96];
			sprintf_s(headerBuf, "Channel: %s (%d entries)", ch.key.c_str(), static_cast<int>(ch.entries.size()));
			if (ImGui::TreeNodeEx(headerBuf, ImGuiTreeNodeFlags_DefaultOpen))
			{
				if (!ch.entries.empty())
				{
					int activeIdx = ch.activeIndex;
					if (ImGui::SliderInt("Active Index", &activeIdx, 0, static_cast<int>(ch.entries.size()) - 1))
					{
						SelectChannelIndex(ch.key, activeIdx);
					}
				}
				if (ImGui::SmallButton("+ Add Entry"))
				{
					LoadoutEntry added;
					added.id = ch.key + "_" + std::to_string(ch.entries.size());
					added.displayName = "New " + ch.key + " Entry";
					ch.entries.push_back(std::move(added));
				}

				int removeIdx = -1;
				for (size_t ei = 0; ei < ch.entries.size(); ++ei)
				{
					LoadoutEntry& e = ch.entries[ei];
					ImGui::PushID(static_cast<int>(ei));
					char entryLabel[128];
					sprintf_s(entryLabel, "[%d] %s", static_cast<int>(ei), e.displayName.c_str());
					if (ImGui::TreeNode(entryLabel))
					{
						char buf[128];
						auto EditStr = [&](const char* label, std::string& field) -> bool
						{
							sprintf_s(buf, "%s", field.c_str());
							if (ImGui::InputText(label, buf, sizeof(buf)))
							{
								field = buf;
								return true;
							}
							return false;
						};
						EditStr("Display Name", e.displayName);
						EditStr("Icon Style", e.iconStyle);
						EditStr("Icon Texture", e.iconTexPath);
						EditStr("Target State", e.targetStateName);
						EditStr("Anim Prefix", e.animPrefix);
						if (EditBoneCombo("Stance Split Bone", e.stanceSplitBone)) poseEdited = true;
						if (ImGui::Checkbox("Stance Additive", &e.stanceAdditive)) poseEdited = true;
						if (ImGui::DragFloat("Walk Ref Speed", &e.walkRefSpeed, 0.25f, 0.5f, 60.0f)) poseEdited = true;
						if (ImGui::DragFloat("Run Speed Threshold", &e.runSpeedThreshold, 0.5f, 0.0f, 100.0f)) poseEdited = true;

						ImGui::Separator();
						ImGui::TextUnformatted("Idle Stance");
						if (EditStr("Idle Stance Clip", e.stancePoseClip)) poseEdited = true;
						if (ImGui::SliderFloat("Idle Stance Weight", &e.stanceWeight, 0.0f, 1.0f)) poseEdited = true;
						if (EditBoneOffsetsSection("Idle Hand/Arm Bone Offsets", e.stanceBoneOffsets)) poseEdited = true;

						ImGui::Separator();
						ImGui::TextUnformatted("Walk Stance");
						if (EditStr("Walk Stance Clip (optional)", e.walkStanceClip)) poseEdited = true;
						if (ImGui::SliderFloat("Walk Stance Weight", &e.walkStanceWeight, 0.0f, 1.0f)) poseEdited = true;
						if (EditBoneOffsetsSection("Walk Hand/Arm Bone Offsets", e.walkBoneOffsets, "Copy From Idle", &e.stanceBoneOffsets)) poseEdited = true;

						ImGui::Separator();
						ImGui::TextUnformatted("Run Stance");
						if (EditStr("Run Stance Clip (optional)", e.runStanceClip)) poseEdited = true;
						if (ImGui::SliderFloat("Run Stance Weight", &e.runStanceWeight, 0.0f, 1.0f)) poseEdited = true;
						if (EditBoneOffsetsSection("Run Hand/Arm Bone Offsets", e.runBoneOffsets, "Copy From Idle", &e.stanceBoneOffsets, "Copy From Walk", &e.walkBoneOffsets)) poseEdited = true;

						if (ImGui::TreeNode("Advanced: Run Upper-Body Overlay"))
						{
							if (EditStr("Run Overlay Clip", e.runOverlayClip)) poseEdited = true;
							if (EditBoneCombo("Run Overlay Split Bone", e.runOverlaySplitBone)) poseEdited = true;
							if (ImGui::SliderFloat("Run Overlay Weight", &e.runOverlayWeight, 0.0f, 1.0f)) poseEdited = true;
							if (ImGui::SliderFloat("Run Stance Weight Scale", &e.runStanceWeightScale, 0.0f, 1.0f)) poseEdited = true;
							ImGui::TreePop();
						}
						ImGui::Separator();

						EditStr("Draw Clip", e.drawAnimClip);
						EditStr("Sheathe Clip", e.sheatheAnimClip);
						EditBoneCombo("Draw Split Bone", e.drawSplitBone);
						ImGui::SliderFloat("Draw Swap Ratio", &e.drawSocketSwapRatio, 0.0f, 1.0f);
						ImGui::SliderFloat("Sheathe Swap Ratio", &e.sheatheSocketSwapRatio, 0.0f, 1.0f);
						EditStr("Attached Child Tag", e.attachedChildTag);
						EditStr("Equipped Socket", e.equippedSocketName);
						EditStr("Holster Socket", e.holsterSocketName);
						ImGui::Checkbox("Hide When Unequipped", &e.hideWhenUnequipped);
						ImGui::Checkbox("Grants Guard", &e.grantsGuardCapability);

						int cType = static_cast<int>(e.consumableType);
						const char* cTypes[] = { "None", "HealHP", "RestoreMana", "RestoreStamina", "TriggerCombatState" };
						if (ImGui::Combo("Consumable Type", &cType, cTypes, 5))
						{
							e.consumableType = static_cast<LoadoutConsumableType>(cType);
						}
						ImGui::DragFloat("Restore Amount", &e.restoreAmount, 1.0f, 0.0f, 999.0f);
						ImGui::DragInt("Max Charges", &e.maxCharges, 1, 0, 99);
						ImGui::DragInt("Current Charges", &e.currentCharges, 1, 0, 99);
						ImGui::DragFloat("Mana Cost", &e.manaCost, 1.0f, 0.0f, 500.0f);
						ImGui::DragFloat("Cooldown (s)", &e.cooldownDuration, 0.1f, 0.0f, 60.0f);
						ImGui::ColorEdit4("Accent Color", &e.accentColor.x);

						if (ImGui::SmallButton("Delete Entry")) removeIdx = static_cast<int>(ei);
						ImGui::TreePop();
					}
					ImGui::PopID();
				}
				if (removeIdx >= 0)
				{
					ch.entries.erase(ch.entries.begin() + removeIdx);
					if (!ch.entries.empty()) ch.activeIndex = std::clamp(ch.activeIndex, 0, static_cast<int>(ch.entries.size()) - 1);
					else ch.activeIndex = 0;
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}

		// Snap-evaluate pose layers immediately so tweaks show in the viewport even when the Editor is paused.
		if (poseEdited)
		{
			UpdateStanceAndSwapLayers(true, 0.0f);
			if (m_model)
			{
				m_model->Update(0.0f);
			}
		}
	}
#else
	void EquipmentLoadoutComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
