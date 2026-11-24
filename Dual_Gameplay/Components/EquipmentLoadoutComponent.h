#pragma once
#include "SimpleMath.h"
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include <string>
#include <vector>

namespace HEIN
{
	class Actor;
	class ActorManager;
	struct CombatBlackBoard;
	class CombatStateMachineComponent;
	class HealthComponent;

	// Effect executed when an active slot entry is triggered (flasks, buffs, or state actions).
	enum class LoadoutConsumableType
	{
		None = 0,
		HealHP = 1,
		RestoreMana = 2,
		RestoreStamina = 3,
		TriggerCombatState = 4
	};

	// Generic data-driven equipment, spell, or item entry inside any named loadout channel.
	struct LoadoutEntry
	{
		std::string id;
		std::string displayName;
		std::string iconStyle;
		std::string iconTexPath;
		std::string keybindLabel;

		// Combat / animation linkage
		std::string targetStateName;
		std::string animPrefix;
		std::string stancePoseClip;
		std::string stanceSplitBone = "Spine";
		float stanceWeight = 0.85f;
		bool stanceAdditive = false;

		// Locomotion-state stance overrides & speeds (Walk & Run inherit Idle when left empty)
		std::string walkStanceClip;
		float walkStanceWeight = 0.85f;
		float walkRefSpeed = 12.0f;
		std::string runStanceClip;
		float runStanceWeight = 0.85f;

		// Optional running upper-body overlay (e.g. "Run_Upper" -> original Knight_Run_Fwd)
		std::string runOverlayClip;
		std::string runOverlaySplitBone = "Spine1";
		float runOverlayWeight = 0.95f;
		float runSpeedThreshold = 26.0f;
		float runStanceWeightScale = 0.0f;

		// Live Inspector-editable per-bone local Euler tweaks (degrees) for Idle, Walk, and Run stances
		std::vector<BoneRotationOffset> stanceBoneOffsets;
		std::vector<BoneRotationOffset> walkBoneOffsets;
		std::vector<BoneRotationOffset> runBoneOffsets;

		// Timed Draw / Sheathe transition settings
		std::string drawAnimClip;
		std::string sheatheAnimClip;
		std::string drawSplitBone = "Spine";
		float drawSocketSwapRatio = 0.52f;
		float sheatheSocketSwapRatio = 0.48f;

		// Attached child prop & socket switching (e.g. "Sword": "WeaponSocket" <-> "HolsterSocket")
		std::string attachedChildTag;
		std::string equippedSocketName = "WeaponSocket";
		std::string holsterSocketName = "HolsterSocket";
		bool hideWhenUnequipped = false;
		bool grantsGuardCapability = false;

		// Consumable / cooldown parameters
		LoadoutConsumableType consumableType = LoadoutConsumableType::None;
		float restoreAmount = 45.0f;
		int maxCharges = 0;
		int currentCharges = 0;
		float manaCost = 0.0f;
		float cooldownDuration = 0.0f;
		float cooldownRemaining = 0.0f;

		DirectX::SimpleMath::Vector4 accentColor = DirectX::SimpleMath::Vector4(0.85f, 0.72f, 0.36f, 1.0f);
	};

	// Named slot cycle ring (e.g. "Spells", "Items", "RightHand", "LeftHand", or custom keys).
	struct LoadoutChannel
	{
		std::string key;
		std::vector<LoadoutEntry> entries;
		int activeIndex = 0;
	};

	// Multi-channel loadout manager driving weapon poses, timed Draw/Sheathe socket swaps,
	// consumable charges, spell overrides, and cooldowns for any actor in the scene.
	class EquipmentLoadoutComponent : public IComponent
	{
	private:
		enum class SwapPhase
		{
			Idle = 0,
			Sheathing = 1,
			Drawing = 2
		};

		enum class StancePreviewMode
		{
			Auto = 0,
			Idle = 1,
			Walk = 2,
			Run = 3
		};

		ActorManager* m_actorManager = nullptr;
		CombatBlackBoard* m_blackboard = nullptr;
		SkinnedModelComponent* m_model = nullptr;
		CombatStateMachineComponent* m_stateMachine = nullptr;
		HealthComponent* m_health = nullptr;

		std::vector<LoadoutChannel> m_channels;

		// Tracks an asynchronous mid-clip Draw/Sheathe swap for one channel.
		SwapPhase m_swapPhase = SwapPhase::Idle;
		std::string m_swapChannelKey;
		int m_swapFromIndex = -1;
		int m_swapTargetIndex = -1;
		bool m_swapSocketSwapped = false;
		std::string m_visualActiveChannelKey = "RightHand";

		// Brief HUD pulse timer when an activation fails (e.g., 0 flask charges).
		std::string m_alertChannelKey;
		float m_alertFlashTimer = 0.0f;

		// Cached baseline guard flag for actors that do not configure hand weapon entries.
		bool m_hasCapturedDefaultGuard = false;
		bool m_defaultGuardCapability = false;
		StancePreviewMode m_stancePreviewMode = StancePreviewMode::Auto;
		float m_smoothedWalkAlpha = 0.0f;
		float m_smoothedRunAlpha = 0.0f;

		void RefreshCachedComponents();
		void MigrateLegacyBlackboardSpells();
		void ApplyEntryVisualsImmediate(const LoadoutEntry* activeEntry);
		void UpdateChildAttachment(const LoadoutEntry& entry, bool toHandSocket);
		void UpdateStanceAndSwapLayers(bool snapImmediate = false, float deltaTime = 0.0f);
		void StartDrawPhase(const LoadoutChannel& channel, int targetIdx);
		void FinalizePendingSwapImmediate();
		bool IsCombatBusyOrRestricted() const;
		void TriggerAlertFlash(const std::string& channelKey, float duration = 0.45f);
		static int MapHumanoidBoneName(const std::string& boneName);
		static const char* HumanoidBoneToName(int boneIndex);

	public:
		EquipmentLoadoutComponent(Actor* owner, ActorManager* actorManager);

		std::string GetComponentName() const override { return "EquipmentLoadoutComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

		void Start() override;
		void Update(float deltaTime) override;

		void CycleChannel(const std::string& channelKey, int step = 1);
		void ResetChannelToFirst(const std::string& channelKey);
		void SelectChannelIndex(const std::string& channelKey, int index);
		bool ActivateChannel(const std::string& channelKey);

		LoadoutChannel* FindChannelMutable(const std::string& channelKey);
		const LoadoutChannel* FindChannel(const std::string& channelKey) const;
		LoadoutChannel& GetOrCreateChannel(const std::string& channelKey);
		const std::vector<LoadoutChannel>& GetChannels() const noexcept { return m_channels; }

		const LoadoutEntry* GetActiveEntry(const std::string& channelKey) const;
		int GetActiveIndex(const std::string& channelKey) const;
		bool IsSwapping() const noexcept { return m_swapPhase != SwapPhase::Idle; }
		float GetAlertFlashTimer(const std::string& channelKey) const noexcept
		{
			return (m_alertChannelKey == channelKey) ? m_alertFlashTimer : 0.0f;
		}

		bool ResolveAttackStateOverride(const std::string& eventName, std::string& inOutTargetState) const;
		void TriggerCooldownByState(const std::string& stateName);
		bool IsStateOnCooldown(const std::string& stateName) const;

		void SyncEquippedVisuals(bool instant = true);
		void ResetRuntimeState();
	};
}
