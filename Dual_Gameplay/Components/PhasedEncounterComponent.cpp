#include "pch.h"
#include "PhasedEncounterComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/ContextualHintComponent.h"
#include "Components/PossessableComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Factory/ActorFactory.h"
#include "../../External/Engine/Assets/AssetRegistry.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/Game.h"
#include "../../External/Engine/Message/Messenger.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace HEIN
{
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_phaseFeatherTex;
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_phaseDiamondTex;
	static bool s_phaseCleanupRegistered = false;

	static void EnsurePhaseTextureCleanup()
	{
		if (!s_phaseCleanupRegistered)
		{
			s_phaseCleanupRegistered = true;
			Game::RegisterDeviceCleanupCallback([]()
			{
				s_phaseFeatherTex.Reset();
				s_phaseDiamondTex.Reset();
			});
		}
	}

	// Soft horizontal mist gradient (zero hard box edges) for Soulslike top-center typography.
	static ID3D11ShaderResourceView* GetOrCreatePhaseFeatherTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsurePhaseTextureCleanup();
		if (s_phaseFeatherTex) return s_phaseFeatherTex.Get();

		constexpr int kW = 96;
		uint32_t pixels[kW] = {};
		for (int x = 0; x < kW; ++x)
		{
			const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(kW);
			const float dist = std::abs(u - 0.5f) * 2.0f;
			const float fade = std::clamp(1.0f - dist * dist, 0.0f, 1.0f);
			const float smooth = fade * fade * (3.0f - 2.0f * fade);
			const uint8_t a = static_cast<uint8_t>(std::clamp(smooth * 255.0f, 0.0f, 255.0f));
			pixels[x] = (static_cast<uint32_t>(a) << 24) | 0x00FFFFFFu;
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kW;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kW * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_phaseFeatherTex.GetAddressOf()))) return nullptr;
		return s_phaseFeatherTex.Get();
	}

	// Crisp 4-point Elden-style diamond crest for accenting the hairline divider.
	static ID3D11ShaderResourceView* GetOrCreatePhaseDiamondTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsurePhaseTextureCleanup();
		if (s_phaseDiamondTex) return s_phaseDiamondTex.Get();

		constexpr int kS = 24;
		uint32_t pixels[kS * kS] = {};
		for (int y = 0; y < kS; ++y)
		{
			const float v = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
			for (int x = 0; x < kS; ++x)
			{
				const float u = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
				const float manhattan = std::abs(u) + std::abs(v);
				const float alpha = std::clamp((0.88f - manhattan) / 0.20f, 0.0f, 1.0f);
				const uint8_t a = static_cast<uint8_t>(alpha * 255.0f);
				pixels[y * kS + x] = (static_cast<uint32_t>(a) << 24) | 0x00FFFFFFu;
			}
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kS;
		desc.Height = kS;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kS * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_phaseDiamondTex.GetAddressOf()))) return nullptr;
		return s_phaseDiamondTex.Get();
	}

	PhasedEncounterComponent::PhasedEncounterComponent(Actor* owner)
		: IComponent(owner)
	{
		ApplyDefaultTrainingPhases();
	}

	PhasedEncounterComponent::~PhasedEncounterComponent()
	{
		if (Messenger* msg = Messenger::GetInstance())
		{
			msg->UnRegisterObserver(this);
		}
	}

	void PhasedEncounterComponent::ApplyDefaultTrainingPhases()
	{
		m_phases.clear();

		// Phase I: Empty peaceful courtyard with zero opening banner; register all vessels so Soul Sling is unlocked before combat.
		EncounterPhaseSpec p1;
		p1.phaseTitle = "I  -  A W A K E N I N G";
		p1.startCalloutTitle = "";
		p1.startCalloutDetail = "";
		p1.completeCalloutTitle = "V E S S E L S   A W A K E N E D";
		p1.completeCalloutDetail = "First sparring opponent entering from the North pad";
		p1.clearPreviousPhaseSpawns = false;
		p1.postCompleteDelay = 1.6f;
		p1.goals = {
			{ "Register Bodies [Q]", PhaseGoalKind::RegisterAllVessels, 2, 0, false },
			{ "Move [WASD]", PhaseGoalKind::Move, 1, 0, false },
			{ "Sprint [Shift]", PhaseGoalKind::Sprint, 1, 0, false },
			{ "Jump [F]", PhaseGoalKind::Jump, 1, 0, false },
			{ "Dodge [Space]", PhaseGoalKind::Dodge, 1, 0, false },
			{ "Attack [LMB]", PhaseGoalKind::Attack, 1, 0, false }
		};
		m_phases.push_back(std::move(p1));

		// Phase II: Slow, low-damage defeatable sparring minion spawned at the distant North pad.
		EncounterPhaseSpec p2;
		p2.phaseTitle = "II  -  F I R S T   S P A R";
		p2.startCalloutTitle = "";
		p2.startCalloutDetail = "";
		p2.completeCalloutTitle = "O P P O N E N T   F E L L E D";
		p2.completeCalloutDetail = "Next challenger entering from a flank spawn point";
		p2.clearPreviousPhaseSpawns = true;
		p2.postCompleteDelay = 1.6f;
		p2.goals = {
			{ "Perfect Parry [RMB]", PhaseGoalKind::PerfectParry, 1, 0, false },
			{ "Defeat Sparring Opponent", PhaseGoalKind::DefeatSpawnedEnemies, 1, 0, false }
		};
		PhaseSpawnEntry dummyMinion;
		dummyMinion.prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		dummyMinion.spawnPointName = "TrainingSpawnPoint_North";
		dummyMinion.spawnPosition = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 145.0f);
		dummyMinion.spawnYawDegrees = 0.0f;
		dummyMinion.minDistanceFromPlayer = 80.0f;
		dummyMinion.scaleMultiplier = 1.0f;
		dummyMinion.maxHealth = 65.0f;
		dummyMinion.aiProfile = EnemyAIProfile::BeginnerDummy;
		dummyMinion.nonLethalCombat = false;
		dummyMinion.nonLethalOutgoing = true;
		dummyMinion.outgoingDamageMultiplier = 0.45f;
		dummyMinion.hasMultiParryStagger = false;
		dummyMinion.aggroRange = 220.0f;
		p2.spawns.push_back(dummyMinion);
		m_phases.push_back(std::move(p2));

		// Phase III: Stepped-up lane guardian teaching Soul Slingshot swaps & defeating a steadier foe.
		EncounterPhaseSpec p3;
		p3.phaseTitle = "III  -  S O U L   S L I N G S H O T";
		p3.startCalloutTitle = "";
		p3.startCalloutDetail = "";
		p3.completeCalloutTitle = "S O U L   S L I N G   M A S T E R E D";
		p3.completeCalloutDetail = "Graduation duel entering from the North arena";
		p3.clearPreviousPhaseSpawns = true;
		p3.postCompleteDelay = 1.8f;
		p3.goals = {
			{ "Soul Sling [Hold Q]", PhaseGoalKind::SoulSling, 1, 0, false },
			{ "Defeat Challenger", PhaseGoalKind::DefeatSpawnedEnemies, 1, 0, false }
		};
		PhaseSpawnEntry sentryMinion;
		sentryMinion.prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		sentryMinion.spawnPointName = "TrainingSpawnPoint_East";
		sentryMinion.spawnPosition = DirectX::SimpleMath::Vector3(95.0f, 0.0f, 115.0f);
		sentryMinion.spawnYawDegrees = 0.0f;
		sentryMinion.minDistanceFromPlayer = 85.0f;
		sentryMinion.scaleMultiplier = 1.0f;
		sentryMinion.maxHealth = 95.0f;
		sentryMinion.aiProfile = EnemyAIProfile::ThreatLaneSentry;
		sentryMinion.nonLethalCombat = false;
		sentryMinion.nonLethalOutgoing = true;
		sentryMinion.outgoingDamageMultiplier = 0.70f;
		sentryMinion.hasMultiParryStagger = false;
		sentryMinion.aggroRange = 240.0f;
		p3.spawns.push_back(sentryMinion);
		m_phases.push_back(std::move(p3));

		// Phase IV: Real-stakes Graduation Duel (1x Elite 2-parry Minion + 1x Flank Minion) at authored spawn points.
		EncounterPhaseSpec p4;
		p4.phaseTitle = "IV  -  G R A D U A T I O N";
		p4.startCalloutTitle = "";
		p4.startCalloutDetail = "";
		p4.completeCalloutTitle = "T R A I N I N G   C O M P L E T E";
		p4.completeCalloutDetail = "Step through the North Archway whenever ready";
		p4.clearPreviousPhaseSpawns = true;
		p4.postCompleteDelay = 1.2f;
		p4.goals = {
			{ "Defeat Graduation Opponents", PhaseGoalKind::DefeatSpawnedEnemies, 1, 0, false }
		};
		PhaseSpawnEntry eliteMinion;
		eliteMinion.prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		eliteMinion.spawnPointName = "TrainingSpawnPoint_North";
		eliteMinion.spawnPosition = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 145.0f);
		eliteMinion.spawnYawDegrees = 0.0f;
		eliteMinion.minDistanceFromPlayer = 85.0f;
		eliteMinion.scaleMultiplier = 1.15f;
		eliteMinion.maxHealth = 125.0f;
		eliteMinion.aiProfile = EnemyAIProfile::FullCombat;
		eliteMinion.nonLethalCombat = false;
		eliteMinion.nonLethalOutgoing = false;
		eliteMinion.outgoingDamageMultiplier = 1.0f;
		eliteMinion.hasMultiParryStagger = true;
		eliteMinion.parriesRequiredForStagger = 2;
		eliteMinion.aggroRange = 260.0f;
		p4.spawns.push_back(eliteMinion);

		PhaseSpawnEntry flankMinion;
		flankMinion.prefabPath = "Resources/Prefabs/Paragon_Minion.prefab.json";
		flankMinion.spawnPointName = "TrainingSpawnPoint_West";
		flankMinion.spawnPosition = DirectX::SimpleMath::Vector3(-95.0f, 0.0f, 115.0f);
		flankMinion.spawnYawDegrees = 0.0f;
		flankMinion.minDistanceFromPlayer = 85.0f;
		flankMinion.scaleMultiplier = 1.0f;
		flankMinion.maxHealth = 85.0f;
		flankMinion.aiProfile = EnemyAIProfile::ThreatLaneSentry;
		flankMinion.nonLethalCombat = false;
		flankMinion.nonLethalOutgoing = false;
		flankMinion.outgoingDamageMultiplier = 0.85f;
		flankMinion.hasMultiParryStagger = false;
		flankMinion.aggroRange = 260.0f;
		p4.spawns.push_back(flankMinion);
		m_phases.push_back(std::move(p4));
	}

	void PhasedEncounterComponent::ResetProgress(ActorManager* actorManager)
	{
		if (actorManager)
		{
			DespawnActiveEnemies(*actorManager);
		}
		else
		{
			m_activeSpawnedIDs.clear();
		}
		for (auto& phase : m_phases)
		{
			for (auto& goal : phase.goals)
			{
				goal.currentCount = 0;
				goal.completed = false;
			}
		}
		m_currentPhaseIndex = 0;
		m_phaseStarted = false;
		m_waitingAdvance = false;
		m_advanceTimer = 0.0f;
		m_allPhasesCompleted = false;
		m_isMovingObserved = false;
	}

	void PhasedEncounterComponent::Start()
	{
		if (m_phases.empty())
		{
			ApplyDefaultTrainingPhases();
		}
		ResetProgress(nullptr);
	}

	void PhasedEncounterComponent::SyncMessengerRegistration(ActorID targetActorID)
	{
		if (targetActorID == m_registeredActorID) return;
		if (Messenger* msg = Messenger::GetInstance())
		{
			if (m_registeredActorID != INVALID_ACTOR_ID)
			{
				msg->UnRegisterObserver(this);
			}
			if (targetActorID != INVALID_ACTOR_ID)
			{
				msg->Register(targetActorID, this);
			}
		}
		m_registeredActorID = targetActorID;
	}

	void PhasedEncounterComponent::IncrementGoalsByKind(PhaseGoalKind kind)
	{
		if (!m_enabled || m_allPhasesCompleted || m_waitingAdvance) return;
		if (m_currentPhaseIndex < 0 || m_currentPhaseIndex >= static_cast<int>(m_phases.size())) return;

		EncounterPhaseSpec& phase = m_phases[m_currentPhaseIndex];
		for (auto& goal : phase.goals)
		{
			if (goal.kind == kind && !goal.completed)
			{
				goal.currentCount = std::min(goal.targetCount, goal.currentCount + 1);
				if (goal.currentCount >= goal.targetCount)
				{
					goal.completed = true;
				}
			}
		}
	}

	void PhasedEncounterComponent::OnMessageAccepted(Message::MessageID messageID)
	{
		if (!m_enabled || !m_isGameplayActive) return;

		if (messageID == GameplayMessage::COMBAT_MOVE_FORWARD ||
			messageID == GameplayMessage::COMBAT_MOVE_BACKWARD ||
			messageID == GameplayMessage::COMBAT_MOVE_LEFT ||
			messageID == GameplayMessage::COMBAT_MOVE_RIGHT)
		{
			m_isMovingObserved = true;
			IncrementGoalsByKind(PhaseGoalKind::Move);
		}
		else if (messageID == GameplayMessage::COMBAT_STOP_MOVEMENT)
		{
			m_isMovingObserved = false;
		}
		else if (messageID == GameplayMessage::COMBAT_SPRINT_START && m_isMovingObserved && !m_isGhostObserved)
		{
			IncrementGoalsByKind(PhaseGoalKind::Sprint);
		}
		else if (messageID == GameplayMessage::COMBAT_ACTION_JUMP && !m_isGhostObserved)
		{
			IncrementGoalsByKind(PhaseGoalKind::Jump);
		}
		else if (messageID == GameplayMessage::COMBAT_ACTION_DODGE && !m_isGhostObserved)
		{
			IncrementGoalsByKind(PhaseGoalKind::Dodge);
		}
		else if (messageID == GameplayMessage::COMBAT_ACTION_ATTACK && !m_isGhostObserved)
		{
			IncrementGoalsByKind(PhaseGoalKind::Attack);
		}
		else if (messageID == GameplayMessage::COMBAT_ACTION_BLOCK && !m_isGhostObserved)
		{
			IncrementGoalsByKind(PhaseGoalKind::Block);
		}
		else if (messageID == GameplayMessage::COMBAT_PERFECT_PARRY)
		{
			IncrementGoalsByKind(PhaseGoalKind::PerfectParry);
		}
		else if (messageID == GameplayMessage::COMBAT_GUARD_COUNTER)
		{
			IncrementGoalsByKind(PhaseGoalKind::GuardCounter);
		}
		else if (messageID == GameplayMessage::COMBAT_SOUL_SLING_NEAR_MISS)
		{
			IncrementGoalsByKind(PhaseGoalKind::SoulSling);
			IncrementGoalsByKind(PhaseGoalKind::NearMissSling);
		}
		else if (messageID == GameplayMessage::COMBAT_SOUL_SLING_SURGE ||
			messageID == GameplayMessage::COMBAT_SOUL_SLING_LINGER_BAIT)
		{
			IncrementGoalsByKind(PhaseGoalKind::SoulSling);
		}
	}

	void PhasedEncounterComponent::DespawnActiveEnemies(ActorManager& actorManager)
	{
		for (ActorID id : m_activeSpawnedIDs)
		{
			if (Actor* actor = actorManager.GetActor(id))
			{
				for (ActorID childID : actor->GetChildren())
				{
					actorManager.DestroyID(childID);
				}
				actorManager.DestroyID(id);
			}
		}
		m_activeSpawnedIDs.clear();
	}

	static bool FindActorPositionByName(ActorManager& actorManager, const std::string& targetName, DirectX::SimpleMath::Vector3& outPos)
	{
		if (targetName.empty()) return false;
		for (const auto& [id, actorPtr] : actorManager.GetAllActors())
		{
			if (!actorPtr || !actorPtr->IsActive()) continue;
			if (StringUtils::ToString(actorPtr->GetTag()) == targetName)
			{
				if (const auto* tr = actorPtr->GetComponent<TransformComponent>())
				{
					outPos = tr->GetPosition();
					return true;
				}
			}
		}
		return false;
	}

	static float HorizontalDistSq(const DirectX::SimpleMath::Vector3& a, const DirectX::SimpleMath::Vector3& b)
	{
		const float dx = a.x - b.x;
		const float dz = a.z - b.z;
		return dx * dx + dz * dz;
	}

	DirectX::SimpleMath::Vector3 PhasedEncounterComponent::ResolveSafeSpawnPosition(
		ActorManager& actorManager,
		Actor* playerActor,
		const PhaseSpawnEntry& entry,
		const std::vector<DirectX::SimpleMath::Vector3>& alreadyChosenPositions
	) const
	{
		DirectX::SimpleMath::Vector3 candidate = entry.spawnPosition;
		FindActorPositionByName(actorManager, entry.spawnPointName, candidate);

		const float minPlayerDist = std::max(0.0f, entry.minDistanceFromPlayer);
		const float minPlayerDistSq = minPlayerDist * minPlayerDist;
		constexpr float kMinSpacingBetweenSpawnsSq = 24.0f * 24.0f;

		auto isOverlappingChosen = [&](const DirectX::SimpleMath::Vector3& pos) -> bool
		{
			for (const auto& used : alreadyChosenPositions)
			{
				if (HorizontalDistSq(pos, used) < kMinSpacingBetweenSpawnsSq) return true;
			}
			return false;
		};

		if (!playerActor) return candidate;
		const auto* playerTr = playerActor->GetComponent<TransformComponent>();
		if (!playerTr) return candidate;
		const DirectX::SimpleMath::Vector3 playerPos = playerTr->GetPosition();

		// Use the authored spawn point directly when it is already safely away from the player and other spawns.
		if (HorizontalDistSq(candidate, playerPos) >= minPlayerDistSq && !isOverlappingChosen(candidate))
		{
			return candidate;
		}

		// Otherwise pick the farthest authored fallback spawn point so enemies never pop in right in front of the player.
		DirectX::SimpleMath::Vector3 bestPos = candidate;
		float bestDistSq = HorizontalDistSq(candidate, playerPos);
		bool foundBetterPoint = false;
		for (const std::string& fallbackName : m_fallbackSpawnPointNames)
		{
			DirectX::SimpleMath::Vector3 pt;
			if (!FindActorPositionByName(actorManager, fallbackName, pt)) continue;
			if (isOverlappingChosen(pt)) continue;
			const float dSq = HorizontalDistSq(pt, playerPos);
			if (dSq > bestDistSq)
			{
				bestDistSq = dSq;
				bestPos = pt;
				foundBetterPoint = true;
			}
		}
		if (foundBetterPoint && bestDistSq >= minPlayerDistSq)
		{
			return bestPos;
		}

		// Last-resort safety push: place the enemy at least minPlayerDist away along the arena vector.
		DirectX::SimpleMath::Vector3 away(bestPos.x - playerPos.x, 0.0f, bestPos.z - playerPos.z);
		if (away.LengthSquared() < 1.0f)
		{
			away = DirectX::SimpleMath::Vector3(0.0f, 0.0f, (playerPos.z > 80.0f) ? -1.0f : 1.0f);
		}
		away.Normalize();
		DirectX::SimpleMath::Vector3 safePos = playerPos + away * std::max(minPlayerDist, 60.0f);
		safePos.x = std::clamp(safePos.x, -150.0f, 150.0f);
		safePos.y = candidate.y;
		safePos.z = std::clamp(safePos.z, -65.0f, 220.0f);
		return safePos;
	}

	void PhasedEncounterComponent::SpawnPhaseEnemies(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* playerActor,
		const EncounterPhaseSpec& phase
	)
	{
		if (phase.clearPreviousPhaseSpawns)
		{
			DespawnActiveEnemies(actorManager);
		}

		std::vector<DirectX::SimpleMath::Vector3> chosenSpawnPositions;
		for (const PhaseSpawnEntry& entry : phase.spawns)
		{
			if (entry.prefabPath.empty()) continue;
			const DirectX::SimpleMath::Vector3 resolvedSpawnPos = ResolveSafeSpawnPosition(
				actorManager, playerActor, entry, chosenSpawnPositions
			);
			chosenSpawnPositions.push_back(resolvedSpawnPos);

			const AssetRef ref{ INVALID_ASSET_ID, entry.prefabPath };
			Actor* spawned = actorManager.InstantiatePrefab(ref, gameContext, &resolvedSpawnPos);
			if (!spawned) continue;

			// Compute clean yaw facing the player on spawn so newly arrived enemies never face backwards into a wall.
			float spawnYawRad = DirectX::XMConvertToRadians(entry.spawnYawDegrees);
			if (playerActor)
			{
				if (const auto* playerTr = playerActor->GetComponent<TransformComponent>())
				{
					const DirectX::SimpleMath::Vector3 toPlayer = playerTr->GetPosition() - resolvedSpawnPos;
					if (toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z > 1.0f)
					{
						spawnYawRad = std::atan2(-toPlayer.x, -toPlayer.z);
					}
				}
			}

			// Apply configured orientation and scale multiplier cleanly on top of prefab base scale.
			if (auto* tr = spawned->GetComponent<TransformComponent>())
			{
				tr->SetPosition(resolvedSpawnPos);
				tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, spawnYawRad, 0.0f));
				if (std::abs(entry.scaleMultiplier - 1.0f) > 0.001f)
				{
					tr->SetScale(tr->GetScale() * entry.scaleMultiplier);
				}
			}

			if (auto* health = spawned->GetComponent<HealthComponent>())
			{
				health->SetMaxHealth(entry.maxHealth);
				health->SetCurrentHealth(entry.maxHealth);
				health->SetInvincible(false);
				health->SetGameplayInvincible(false);
			}
			if (auto* rb = spawned->GetComponent<RigidBodyComponent>())
			{
				rb->SetKinematic(false);
				rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
			}
			if (auto* cm = spawned->GetComponent<CharacterMovementComponent>())
			{
				cm->ClearImpulse();
			}
			else
			{
				spawned->AddComponent<CharacterMovementComponent>();
			}
			if (!spawned->GetComponent<ShockwaveEmitterComponent>())
			{
				spawned->AddComponent<ShockwaveEmitterComponent>(&actorManager);
			}
			if (auto* bb = spawned->GetComponent<CombatBlackBoard>())
			{
				bb->nonLethalCombat = entry.nonLethalCombat;
				bb->nonLethalOutgoing = entry.nonLethalOutgoing;
				bb->outgoingDamageMultiplier = std::clamp(entry.outgoingDamageMultiplier, 0.05f, 5.0f);
				bb->hasMultiParryStagger = entry.hasMultiParryStagger;
				bb->parriesRequiredForStagger = std::max(1, entry.parriesRequiredForStagger);
				bb->phase2ParriesRequired = std::max(1, entry.parriesRequiredForStagger);
			}
			if (auto* bt = spawned->GetComponent<BehaviourTreeComponent>())
			{
				bt->SetAIProfile(entry.aiProfile);
				bt->m_spawnPosition = resolvedSpawnPos;
				bt->m_hasSetSpawnPosition = true;
				bt->m_aggroRange = entry.aggroRange;
				bt->SetPaused(false);
			}
			if (auto* sm = spawned->GetComponent<CombatStateMachineComponent>())
			{
				sm->ChangeState("Idle");
			}
			if (auto* animator = spawned->GetComponent<AnimatorComponent>())
			{
				animator->SetEnableRootMotion(true);
			}

			// Re-link all child weapon socket attachments directly to this spawned instance ID.
			for (ActorID childID : spawned->GetChildren())
			{
				if (Actor* child = actorManager.GetActor(childID))
				{
					if (auto* sock = child->GetComponent<SocketAttachmentComponent>())
					{
						sock->Initialize(spawned->GetID(), sock->GetSocketName());
					}
				}
			}

			ActorFactory::SetupEnemyAI(spawned, &actorManager, playerActor ? playerActor->GetID() : INVALID_ACTOR_ID);

			// Emit a subtle arrival burst so the player immediately spots the newly materialized opponent at its spawn pad.
			if (auto* particle = spawned->GetComponent<ParticleComponent>())
			{
				CombatImpactDesc arrival;
				arrival.contactPoint = resolvedSpawnPos + DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f);
				arrival.contactNormal = DirectX::SimpleMath::Vector3::Up;
				arrival.intensity = 1.4f;
				arrival.impactType = CombatImpactType::Parry;
				particle->OnCombatImpact(arrival);
			}

			m_activeSpawnedIDs.push_back(spawned->GetID());
		}
	}

	void PhasedEncounterComponent::EmitCallout(
		ActorManager& actorManager,
		const std::string& title,
		const std::string& detail,
		const DirectX::SimpleMath::Vector4& accent,
		float duration
	)
	{
		if (title.empty()) return;
		for (ContextualHintComponent* hint : actorManager.GetActiveComponents<ContextualHintComponent>())
		{
			if (hint)
			{
				hint->TriggerDiscoveryCallout(title, detail, accent, duration);
			}
		}
	}

	bool PhasedEncounterComponent::AreCurrentPhaseGoalsComplete(ActorManager& actorManager) const
	{
		if (m_currentPhaseIndex < 0 || m_currentPhaseIndex >= static_cast<int>(m_phases.size())) return false;
		const EncounterPhaseSpec& phase = m_phases[m_currentPhaseIndex];
		if (phase.goals.empty()) return false;

		for (const auto& goal : phase.goals)
		{
			if (goal.kind == PhaseGoalKind::DefeatSpawnedEnemies)
			{
				bool anyAlive = false;
				for (ActorID id : m_activeSpawnedIDs)
				{
					Actor* a = actorManager.GetActor(id);
					if (!a || !a->IsActive()) continue;
					const auto* hp = a->GetComponent<HealthComponent>();
					if (!hp || !hp->isDead())
					{
						anyAlive = true;
						break;
					}
				}
				if (anyAlive) return false;
			}
			else if (!goal.completed)
			{
				return false;
			}
		}
		return true;
	}

	void PhasedEncounterComponent::UpdateDirector(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* playerActor,
		bool isGhost,
		bool isGameplayActive,
		float deltaTime
	)
	{
		m_isGameplayActive = isGameplayActive;
		m_isGhostObserved = isGhost;
		m_observedPlayerID = playerActor ? playerActor->GetID() : INVALID_ACTOR_ID;
		SyncMessengerRegistration(m_observedPlayerID);

		if (!m_enabled || !isGameplayActive || m_allPhasesCompleted || m_phases.empty()) return;
		if (m_currentPhaseIndex < 0 || m_currentPhaseIndex >= static_cast<int>(m_phases.size())) return;

		const float safeDt = (deltaTime > 0.0f && deltaTime < 0.25f) ? deltaTime : 0.016f;
		const float targetHudAlpha = (m_enabled && m_showChecklistHUD && isGameplayActive && !m_waitingAdvance) ? 1.0f : 0.0f;
		m_hudFadeAlpha += (targetHudAlpha - m_hudFadeAlpha) * std::min(1.0f, safeDt * 6.0f);
		EncounterPhaseSpec& phase = m_phases[m_currentPhaseIndex];

		// Launch current phase on its first active tick.
		if (!m_phaseStarted)
		{
			m_phaseStarted = true;
			SpawnPhaseEnemies(gameContext, actorManager, playerActor, phase);
			EmitCallout(
				actorManager,
				phase.startCalloutTitle,
				phase.startCalloutDetail,
				DirectX::SimpleMath::Vector4(0.45f, 0.86f, 1.0f, 1.0f),
				3.2f
			);
		}

		// Automatically tick off PossessVessel once the player inhabits any non-ghost vessel.
		if (!isGhost && playerActor != nullptr)
		{
			IncrementGoalsByKind(PhaseGoalKind::PossessVessel);
		}

		// Track vessel registration across all active PossessableComponents so Soul Sling is unlocked before combat.
		int totalVessels = 0;
		int registeredVessels = 0;
		for (const PossessableComponent* possessable : actorManager.GetActiveComponents<PossessableComponent>())
		{
			if (!possessable || !possessable->GetOwner() || !possessable->GetOwner()->IsActive()) continue;
			++totalVessels;
			if (possessable->IsRegistered() || possessable->IsOccupied())
			{
				++registeredVessels;
			}
		}
		for (auto& g : phase.goals)
		{
			if (g.kind == PhaseGoalKind::RegisterAllVessels)
			{
				g.targetCount = std::max(1, totalVessels);
				g.currentCount = std::min(g.targetCount, registeredVessels);
				g.completed = (totalVessels > 0 && registeredVessels >= totalVessels);
			}
		}

		// Prune dead/destroyed enemies from tracking list and mark DefeatSpawnedEnemies goal when cleared.
		if (!m_activeSpawnedIDs.empty())
		{
			bool anyAlive = false;
			for (ActorID id : m_activeSpawnedIDs)
			{
				Actor* a = actorManager.GetActor(id);
				if (!a || !a->IsActive()) continue;
				const auto* hp = a->GetComponent<HealthComponent>();
				if (!hp || !hp->isDead())
				{
					anyAlive = true;
					break;
				}
			}
			if (!anyAlive)
			{
				for (auto& g : phase.goals)
				{
					if (g.kind == PhaseGoalKind::DefeatSpawnedEnemies)
					{
						g.currentCount = g.targetCount;
						g.completed = true;
					}
				}
			}
		}

		if (m_waitingAdvance)
		{
			m_advanceTimer -= safeDt;
			if (m_advanceTimer <= 0.0f)
			{
				m_waitingAdvance = false;
				m_currentPhaseIndex++;
				m_phaseStarted = false;
				if (m_currentPhaseIndex >= static_cast<int>(m_phases.size()))
				{
					m_allPhasesCompleted = true;
				}
			}
			return;
		}

		if (AreCurrentPhaseGoalsComplete(actorManager))
		{
			m_waitingAdvance = true;
			m_advanceTimer = std::max(0.25f, phase.postCompleteDelay);
			EmitCallout(
				actorManager,
				phase.completeCalloutTitle,
				phase.completeCalloutDetail,
				DirectX::SimpleMath::Vector4(0.98f, 0.84f, 0.42f, 1.0f),
				3.0f
			);
		}
	}

	void PhasedEncounterComponent::Draw2D(GameContext& gameContext)
	{
		if (!m_enabled || !m_showChecklistHUD || !m_isGameplayActive) return;
		if (!gameContext.showUI || gameContext.isSceneViewPass) return;

		const float alpha = m_allPhasesCompleted ? 0.92f : m_hudFadeAlpha;
		if (alpha <= 0.02f) return;

		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		DirectX::SpriteBatch* spriteBatch = gameContext.spriteBatch;
		if (!device || !spriteBatch) return;

		if (m_cachedDevice != device)
		{
			m_cachedDevice = device;
			m_titleFont.reset();
			m_bodyFont.reset();
		}
		if (!m_titleFont && !m_titleFontPath.empty())
		{
			m_titleFont = UIButtonComponent::GetOrCreateFont(device, StringUtils::ToWString(m_titleFontPath));
		}
		if (!m_bodyFont && !m_bodyFontPath.empty())
		{
			m_bodyFont = UIButtonComponent::GetOrCreateFont(device, StringUtils::ToWString(m_bodyFontPath));
		}
		DirectX::SpriteFont* bodyFont = m_bodyFont ? m_bodyFont.get() : m_titleFont.get();
		ID3D11ShaderResourceView* featherTex = GetOrCreatePhaseFeatherTexture(device);
		ID3D11ShaderResourceView* diamondTex = GetOrCreatePhaseDiamondTexture(device);
		if (!m_titleFont || !bodyFont || !featherTex || !diamondTex) return;

		D3D11_VIEWPORT vp = gameContext.gameViewport;
		if (vp.Width <= 0.0f || vp.Height <= 0.0f)
		{
			vp = gameContext.deviceResources.GetScreenViewport();
		}
		const float scaleX = vp.Width / kRefWidth;
		const float scaleY = vp.Height / kRefHeight;
		const float minScale = std::min(scaleX, scaleY);

		// Minimalist Soulslike top-center header + inline remaining verbs (zero boxes, zero checkboxes).
		std::string titleStr;
		std::string inlineVerbs;
		if (m_allPhasesCompleted || m_currentPhaseIndex >= static_cast<int>(m_phases.size()))
		{
			titleStr = m_completedBannerText;
			inlineVerbs = "Walk through the golden archway ahead when ready";
		}
		else
		{
			const EncounterPhaseSpec& phase = m_phases[m_currentPhaseIndex];
			titleStr = phase.phaseTitle;
			for (const auto& g : phase.goals)
			{
				if (g.completed) continue;
				if (!inlineVerbs.empty()) inlineVerbs += "   /   ";
				inlineVerbs += g.label;
				if (g.targetCount > 1)
				{
					inlineVerbs += " (" + std::to_string(g.currentCount) + "/" + std::to_string(g.targetCount) + ")";
				}
			}
		}

		const std::wstring wTitle = StringUtils::ToWString(titleStr);
		const std::wstring wBody = StringUtils::ToWString(inlineVerbs);

		const float titleScale = minScale * 0.34f;
		const float bodyScale = (bodyFont == m_bodyFont.get()) ? (minScale * 0.72f) : (minScale * 0.26f);

		const DirectX::SimpleMath::Vector2 titleSize = DirectX::SimpleMath::Vector2(m_titleFont->MeasureString(wTitle.c_str())) * titleScale;
		const DirectX::SimpleMath::Vector2 bodySize = wBody.empty()
			? DirectX::SimpleMath::Vector2::Zero
			: DirectX::SimpleMath::Vector2(bodyFont->MeasureString(wBody.c_str())) * bodyScale;

		const float cx = vp.TopLeftX + (kRefWidth * 0.5f) * scaleX;
		const float topY = vp.TopLeftY + 24.0f * scaleY;
		const float contentW = std::max(titleSize.x, bodySize.x);
		const float mistW = std::max(contentW + 170.0f * scaleX, 380.0f * scaleX);
		const float ruleW = std::max(titleSize.x + 110.0f * scaleX, 240.0f * scaleX);
		const float mistH = titleSize.y + (wBody.empty() ? 18.0f : (bodySize.y + 28.0f)) * scaleY;

		// Soft feathered dark-smoke veil behind text so warm gold & alabaster typography reads crisply over white-space.
		RECT mistRect = {
			static_cast<LONG>(cx - mistW * 0.5f),
			static_cast<LONG>(topY - 6.0f * scaleY),
			static_cast<LONG>(cx + mistW * 0.5f),
			static_cast<LONG>(topY + mistH)
		};

		const float ruleY = topY + titleSize.y + 6.0f * scaleY;
		const LONG ruleT = std::max<LONG>(1, static_cast<LONG>(1.5f * minScale));
		RECT ruleRect = {
			static_cast<LONG>(cx - ruleW * 0.5f),
			static_cast<LONG>(ruleY),
			static_cast<LONG>(cx + ruleW * 0.5f),
			static_cast<LONG>(ruleY + ruleT)
		};

		const float dSize = 9.0f * minScale;
		RECT diamondRect = {
			static_cast<LONG>(cx - dSize * 0.5f),
			static_cast<LONG>(ruleY + ruleT * 0.5f - dSize * 0.5f),
			static_cast<LONG>(cx + dSize * 0.5f),
			static_cast<LONG>(ruleY + ruleT * 0.5f + dSize * 0.5f)
		};

		const DirectX::SimpleMath::Vector4 mistCol(0.03f, 0.03f, 0.04f, 0.44f * alpha);
		const DirectX::SimpleMath::Vector4 goldTitleCol(0.96f, 0.86f, 0.60f, 0.96f * alpha);
		const DirectX::SimpleMath::Vector4 goldRuleCol(0.86f, 0.74f, 0.46f, 0.72f * alpha);
		const DirectX::SimpleMath::Vector4 bodyCol(0.95f, 0.94f, 0.91f, 0.92f * alpha);
		const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.78f * alpha);

		spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());
		spriteBatch->Draw(featherTex, mistRect, nullptr, mistCol);
		spriteBatch->Draw(featherTex, ruleRect, nullptr, goldRuleCol);
		spriteBatch->Draw(diamondTex, diamondRect, nullptr, goldTitleCol);

		const DirectX::SimpleMath::Vector2 titlePos(cx - titleSize.x * 0.5f, topY);
		m_titleFont->DrawString(spriteBatch, wTitle.c_str(), DirectX::SimpleMath::Vector2(titlePos.x + 1.0f, titlePos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, titleScale);
		m_titleFont->DrawString(spriteBatch, wTitle.c_str(), titlePos, goldTitleCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, titleScale);

		if (!wBody.empty())
		{
			const DirectX::SimpleMath::Vector2 bodyPos(cx - bodySize.x * 0.5f, ruleY + 8.0f * scaleY);
			bodyFont->DrawString(spriteBatch, wBody.c_str(), DirectX::SimpleMath::Vector2(bodyPos.x + 1.0f, bodyPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, bodyScale);
			bodyFont->DrawString(spriteBatch, wBody.c_str(), bodyPos, bodyCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, bodyScale);
		}
		spriteBatch->End();
	}

	nlohmann::json PhasedEncounterComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["Enabled"] = m_enabled;
		data["ShowChecklistHUD"] = m_showChecklistHUD;
		data["CompletedBannerText"] = m_completedBannerText;
		data["TitleFontPath"] = m_titleFontPath;
		data["BodyFontPath"] = m_bodyFontPath;
		data["FallbackSpawnPointNames"] = m_fallbackSpawnPointNames;
		nlohmann::json phasesArr = nlohmann::json::array();
		for (const auto& p : m_phases)
		{
			nlohmann::json pj;
			pj["PhaseTitle"] = p.phaseTitle;
			pj["StartCalloutTitle"] = p.startCalloutTitle;
			pj["StartCalloutDetail"] = p.startCalloutDetail;
			pj["CompleteCalloutTitle"] = p.completeCalloutTitle;
			pj["CompleteCalloutDetail"] = p.completeCalloutDetail;
			pj["ClearPreviousPhaseSpawns"] = p.clearPreviousPhaseSpawns;
			pj["PostCompleteDelay"] = p.postCompleteDelay;
			nlohmann::json goalsArr = nlohmann::json::array();
			for (const auto& g : p.goals)
			{
				goalsArr.push_back({
					{ "Label", g.label },
					{ "Kind", static_cast<int>(g.kind) },
					{ "TargetCount", g.targetCount }
				});
			}
			pj["Goals"] = goalsArr;
			nlohmann::json spawnsArr = nlohmann::json::array();
			for (const auto& s : p.spawns)
			{
				spawnsArr.push_back({
					{ "PrefabPath", s.prefabPath },
					{ "SpawnPointName", s.spawnPointName },
					{ "Position", { s.spawnPosition.x, s.spawnPosition.y, s.spawnPosition.z } },
					{ "YawDegrees", s.spawnYawDegrees },
					{ "MinDistanceFromPlayer", s.minDistanceFromPlayer },
					{ "ScaleMultiplier", s.scaleMultiplier },
					{ "MaxHealth", s.maxHealth },
					{ "AIProfile", static_cast<int>(s.aiProfile) },
					{ "NonLethalCombat", s.nonLethalCombat },
					{ "NonLethalOutgoing", s.nonLethalOutgoing },
					{ "OutgoingDamageMultiplier", s.outgoingDamageMultiplier },
					{ "HasMultiParryStagger", s.hasMultiParryStagger },
					{ "ParriesRequiredForStagger", s.parriesRequiredForStagger },
					{ "AggroRange", s.aggroRange }
				});
			}
			pj["Spawns"] = spawnsArr;
			phasesArr.push_back(std::move(pj));
		}
		data["Phases"] = phasesArr;
		return data;
	}

	void PhasedEncounterComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		m_enabled = data.value("Enabled", true);
		m_showChecklistHUD = data.value("ShowChecklistHUD", true);
		m_completedBannerText = data.value("CompletedBannerText", std::string("N O R T H   A R C H W A Y   O P E N"));
		m_titleFontPath = data.value("TitleFontPath", std::string("Resources/Font/Cinzel-Bold.spritefont"));
		m_bodyFontPath = data.value("BodyFontPath", std::string("Resources/Font/SegoeUI_18.spritefont"));
		if (data.contains("FallbackSpawnPointNames") && data["FallbackSpawnPointNames"].is_array())
		{
			m_fallbackSpawnPointNames.clear();
			for (const auto& nm : data["FallbackSpawnPointNames"])
			{
				if (nm.is_string()) m_fallbackSpawnPointNames.push_back(nm.get<std::string>());
			}
		}

		if (data.contains("Phases") && data["Phases"].is_array() && !data["Phases"].empty())
		{
			m_phases.clear();
			for (const auto& pj : data["Phases"])
			{
				EncounterPhaseSpec p;
				p.phaseTitle = pj.value("PhaseTitle", std::string("PHASE"));
				p.startCalloutTitle = pj.value("StartCalloutTitle", std::string(""));
				p.startCalloutDetail = pj.value("StartCalloutDetail", std::string(""));
				p.completeCalloutTitle = pj.value("CompleteCalloutTitle", std::string(""));
				p.completeCalloutDetail = pj.value("CompleteCalloutDetail", std::string(""));
				p.clearPreviousPhaseSpawns = pj.value("ClearPreviousPhaseSpawns", true);
				p.postCompleteDelay = std::max(0.2f, pj.value("PostCompleteDelay", 1.6f));
				if (pj.contains("Goals") && pj["Goals"].is_array())
				{
					for (const auto& gj : pj["Goals"])
					{
						PhaseGoalSpec g;
						g.label = gj.value("Label", std::string("Objective"));
						g.kind = static_cast<PhaseGoalKind>(std::clamp(gj.value("Kind", 0), 0, 13));
						g.targetCount = std::max(1, gj.value("TargetCount", 1));
						p.goals.push_back(std::move(g));
					}
				}
				if (pj.contains("Spawns") && pj["Spawns"].is_array())
				{
					for (const auto& sj : pj["Spawns"])
					{
						PhaseSpawnEntry s;
						s.prefabPath = sj.value("PrefabPath", std::string("Resources/Prefabs/Paragon_Minion.prefab.json"));
						s.spawnPointName = sj.value("SpawnPointName", std::string(""));
						if (sj.contains("Position") && sj["Position"].is_array() && sj["Position"].size() == 3)
						{
							s.spawnPosition = DirectX::SimpleMath::Vector3(
								sj["Position"][0].get<float>(),
								sj["Position"][1].get<float>(),
								sj["Position"][2].get<float>()
							);
						}
						s.spawnYawDegrees = sj.value("YawDegrees", 0.0f);
						s.minDistanceFromPlayer = std::max(0.0f, sj.value("MinDistanceFromPlayer", 75.0f));
						s.scaleMultiplier = std::max(0.1f, sj.value("ScaleMultiplier", 1.0f));
						s.maxHealth = std::max(1.0f, sj.value("MaxHealth", 100.0f));
						s.aiProfile = static_cast<EnemyAIProfile>(std::clamp(sj.value("AIProfile", 0), 0, 3));
						s.nonLethalCombat = sj.value("NonLethalCombat", false);
						s.nonLethalOutgoing = sj.value("NonLethalOutgoing", false);
						s.outgoingDamageMultiplier = std::clamp(sj.value("OutgoingDamageMultiplier", 1.0f), 0.05f, 5.0f);
						s.hasMultiParryStagger = sj.value("HasMultiParryStagger", false);
						s.parriesRequiredForStagger = std::max(1, sj.value("ParriesRequiredForStagger", 2));
						s.aggroRange = std::max(10.0f, sj.value("AggroRange", 95.0f));
						p.spawns.push_back(std::move(s));
					}
				}
				m_phases.push_back(std::move(p));
			}
		}
		else
		{
			ApplyDefaultTrainingPhases();
		}
		ResetProgress(nullptr);
	}

#if HEIN_WITH_EDITOR
	void PhasedEncounterComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (ImGui::CollapsingHeader("PhasedEncounterComponent", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Enabled", &m_enabled);
			ImGui::Checkbox("Show Checklist HUD", &m_showChecklistHUD);
			ImGui::Text("Active Phase: %d / %d", m_currentPhaseIndex + 1, static_cast<int>(m_phases.size()));
			ImGui::Text("Active Spawned Enemies: %d", static_cast<int>(m_activeSpawnedIDs.size()));
			if (ImGui::Button("Reset Default Training Phases"))
			{
				ApplyDefaultTrainingPhases();
				ResetProgress(nullptr);
			}
		}
	}
#else
	void PhasedEncounterComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
