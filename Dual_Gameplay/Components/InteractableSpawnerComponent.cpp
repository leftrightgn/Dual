#include "pch.h"
#include "InteractableSpawnerComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Factory/ActorFactory.h"
#include "../../External/Engine/Assets/AssetTypes.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/ParticleComponent.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#include "../../External/Engine/ImGui/imgui_stdlib.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace HEIN
{
	InteractableSpawnerComponent::InteractableSpawnerComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	void InteractableSpawnerComponent::Start()
	{
		m_spawnedIDs.clear();
		m_cooldownTimer = 0.0f;
		m_labelAlpha = 0.0f;
		m_playerInInteractRange = false;
		m_liveSpawnCount = 0;
	}

	void InteractableSpawnerComponent::Update(float deltaTime)
	{
		const float safeDt = (deltaTime > 0.0f && deltaTime < 0.25f) ? deltaTime : 0.016f;
		m_pulseTime += safeDt;
		if (m_cooldownTimer > 0.0f)
		{
			m_cooldownTimer = (std::max)(0.0f, m_cooldownTimer - safeDt);
		}
	}

	void InteractableSpawnerComponent::PruneDeadSpawns(ActorManager& actorManager)
	{
		// Remove destroyed or dead actors from the live roster so the player can summon replacements immediately.
		auto it = m_spawnedIDs.begin();
		while (it != m_spawnedIDs.end())
		{
			Actor* spawned = actorManager.GetActor(*it);
			bool alive = (spawned != nullptr && spawned->IsActive());
			if (alive)
			{
				if (const auto* health = spawned->GetComponent<HealthComponent>())
				{
					if (health->isDead()) alive = false;
				}
			}
			if (!alive)
			{
				it = m_spawnedIDs.erase(it);
			}
			else
			{
				++it;
			}
		}
		m_liveSpawnCount = static_cast<int>(m_spawnedIDs.size());
	}

	DirectX::SimpleMath::Vector3 InteractableSpawnerComponent::ResolveSpawnPosition(
		ActorManager& actorManager,
		int spawnSlotIndex
	) const
	{
		DirectX::SimpleMath::Vector3 basePos = DirectX::SimpleMath::Vector3::Zero;
		bool resolvedNamed = false;
		if (!m_spawnPointName.empty())
		{
			const std::wstring wName = StringUtils::ToWString(m_spawnPointName);
			if (Actor* pt = actorManager.GetActorByName(wName))
			{
				if (const auto* ptTrans = pt->GetComponent<TransformComponent>())
				{
					basePos = ptTrans->GetPosition();
					resolvedNamed = true;
				}
			}
		}
		if (!resolvedNamed && m_owner)
		{
			if (const auto* ownerTrans = m_owner->GetComponent<TransformComponent>())
			{
				basePos = ownerTrans->GetPosition() + m_spawnOffset;
			}
		}
		// Spread simultaneous spawns slightly on X so multiple summoned opponents never overlap on the exact same spot.
		static constexpr float kLateralOffsets[5] = { 0.0f, -24.0f, 24.0f, -44.0f, 44.0f };
		const int idx = (spawnSlotIndex >= 0) ? (spawnSlotIndex % 5) : 0;
		basePos.x += kLateralOffsets[idx];
		return basePos;
	}

	Actor* InteractableSpawnerComponent::SpawnConfiguredPrefab(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* playerActor
	)
	{
		if (m_prefabPath.empty()) return nullptr;

		const DirectX::SimpleMath::Vector3 spawnPos = ResolveSpawnPosition(actorManager, m_liveSpawnCount);
		const AssetRef ref{ INVALID_ASSET_ID, m_prefabPath };
		Actor* spawned = actorManager.InstantiatePrefab(ref, gameContext, &spawnPos);
		if (!spawned) return nullptr;

		float spawnYawRad = 0.0f;
		if (playerActor)
		{
			if (const auto* playerTr = playerActor->GetComponent<TransformComponent>())
			{
				const DirectX::SimpleMath::Vector3 toPlayer = playerTr->GetPosition() - spawnPos;
				if (toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z > 1.0f)
				{
					spawnYawRad = std::atan2(-toPlayer.x, -toPlayer.z);
				}
			}
		}

		if (auto* tr = spawned->GetComponent<TransformComponent>())
		{
			tr->SetPosition(spawnPos);
			tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, spawnYawRad, 0.0f));
			if (std::abs(m_scaleMultiplier - 1.0f) > 0.001f)
			{
				tr->SetScale(tr->GetScale() * m_scaleMultiplier);
			}
		}
		if (auto* health = spawned->GetComponent<HealthComponent>())
		{
			health->SetMaxHealth(m_spawnMaxHealth);
			health->SetCurrentHealth(m_spawnMaxHealth);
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
			bb->nonLethalCombat = false;
			bb->nonLethalOutgoing = m_nonLethalOutgoing;
			bb->outgoingDamageMultiplier = std::clamp(m_outgoingDamageMultiplier, 0.05f, 5.0f);
		}
		if (auto* bt = spawned->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetAIProfile(m_aiProfile);
			bt->m_spawnPosition = spawnPos;
			bt->m_hasSetSpawnPosition = true;
			bt->m_aggroRange = m_aggroRange;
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

		// Re-link any child weapon sockets to the newly instantiated actor ID.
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

		if (auto* particle = spawned->GetComponent<ParticleComponent>())
		{
			CombatImpactDesc arrival;
			arrival.contactPoint = spawnPos + DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f);
			arrival.contactNormal = DirectX::SimpleMath::Vector3::Up;
			arrival.intensity = 1.4f;
			arrival.impactType = CombatImpactType::Parry;
			particle->OnCombatImpact(arrival);
		}

		m_spawnedIDs.push_back(spawned->GetID());
		m_liveSpawnCount = static_cast<int>(m_spawnedIDs.size());
		return spawned;
	}

	void InteractableSpawnerComponent::UpdateInteractable(
		GameContext& gameContext,
		ActorManager& actorManager,
		Actor* playerActor,
		bool isPlaying
	)
	{
		PruneDeadSpawns(actorManager);
		if (!m_enabled || !m_owner || !playerActor || !isPlaying)
		{
			m_playerInInteractRange = false;
			m_labelAlpha = (std::max)(0.0f, m_labelAlpha - 0.08f);
			return;
		}
		const auto* selfTrans = m_owner->GetComponent<TransformComponent>();
		const auto* playerTrans = playerActor->GetComponent<TransformComponent>();
		if (!selfTrans || !playerTrans) return;

		const DirectX::SimpleMath::Vector3 delta = playerTrans->GetPosition() - selfTrans->GetPosition();
		const float planarDist = std::sqrt(delta.x * delta.x + delta.z * delta.z);

		m_playerInInteractRange = (planarDist <= m_interactRadius);
		const float targetAlpha = (planarDist <= m_promptRadius) ? 1.0f : 0.0f;
		m_labelAlpha += (targetAlpha - m_labelAlpha) * 0.16f;

		const bool hasCapacity = (m_maxActiveSpawns <= 0 || m_liveSpawnCount < m_maxActiveSpawns);
		if (m_playerInInteractRange && hasCapacity && m_cooldownTimer <= 0.0f &&
			InputManager::WasActionPressed(gameContext, InputAction::Interact))
		{
			if (SpawnConfiguredPrefab(gameContext, actorManager, playerActor) != nullptr)
			{
				m_cooldownTimer = (std::max)(0.1f, m_cooldownSeconds);
			}
		}
	}

	void InteractableSpawnerComponent::Draw2D(GameContext& gameContext)
	{
		if (!m_enabled || !m_owner || m_labelAlpha <= 0.01f) return;
		if (!gameContext.showUI || gameContext.isSceneViewPass || !gameContext.mainCamera) return;

		const auto* selfTrans = m_owner->GetComponent<TransformComponent>();
		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
		DirectX::SpriteBatch* spriteBatch = gameContext.spriteBatch;
		if (!selfTrans || !device || !context || !spriteBatch) return;

		if (m_cachedDevice != device)
		{
			m_cachedDevice = device;
			m_font.reset();
		}
		if (!m_font && !m_spriteFontPath.empty())
		{
			m_font = UIButtonComponent::GetOrCreateFont(device, StringUtils::ToWString(m_spriteFontPath));
		}
		if (!m_font) return;

		D3D11_VIEWPORT vp = gameContext.gameViewport;
		if (vp.Width <= 0.0f || vp.Height <= 0.0f)
		{
			vp = gameContext.deviceResources.GetScreenViewport();
		}

		const DirectX::SimpleMath::Matrix view = gameContext.mainCamera->GetView();
		const float aspect = (vp.Height > 0.0f) ? (vp.Width / vp.Height) : (kRefWidth / kRefHeight);
		float fov = gameContext.mainCamera->GetFov();
		if (fov <= 0.0f) fov = DirectX::XM_PIDIV4;
		const DirectX::SimpleMath::Matrix proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fov, aspect, 0.1f, 5000.0f);

		const DirectX::SimpleMath::Vector3 worldPos = selfTrans->GetPosition() + m_labelWorldOffset;
		const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
			DirectX::XMLoadFloat3(&worldPos),
			vp.TopLeftX,
			vp.TopLeftY,
			vp.Width,
			vp.Height,
			0.0f,
			1.0f,
			proj,
			view,
			DirectX::XMMatrixIdentity()
		);
		DirectX::SimpleMath::Vector3 screenPt;
		DirectX::XMStoreFloat3(&screenPt, projected);
		if (screenPt.z < 0.0f || screenPt.z > 1.0f) return;

		const bool hasCapacity = (m_maxActiveSpawns <= 0 || m_liveSpawnCount < m_maxActiveSpawns);
		std::string displayText = hasCapacity ? m_promptLabel : m_fullLabel;
		if (m_maxActiveSpawns > 0)
		{
			char buf[128];
			std::snprintf(buf, sizeof(buf), "%s (%d/%d)", displayText.c_str(), m_liveSpawnCount, m_maxActiveSpawns);
			displayText = buf;
		}
		if (displayText.empty()) return;

		const float scaleX = vp.Width / kRefWidth;
		const float scaleY = vp.Height / kRefHeight;
		const float baseScale = m_playerInInteractRange ? 0.44f : 0.36f;
		const float textScale = (std::min)(scaleX, scaleY) * baseScale;
		const float bobOffset = std::sin(m_pulseTime * 2.5f) * 3.0f * scaleY;
		const std::wstring wLabel = StringUtils::ToWString(displayText);
		const DirectX::SimpleMath::Vector2 textSize = DirectX::SimpleMath::Vector2(m_font->MeasureString(wLabel.c_str())) * textScale;
		const DirectX::SimpleMath::Vector2 pos(screenPt.x - textSize.x * 0.5f, screenPt.y - textSize.y * 0.5f + bobOffset);

		const float effectiveAlpha = m_labelAlpha * (m_playerInInteractRange ? 1.0f : 0.65f);
		const DirectX::SimpleMath::Vector4 shadowCol(0.05f, 0.05f, 0.08f, 0.82f * effectiveAlpha);
		const DirectX::SimpleMath::Vector4 activeTint = hasCapacity
			? m_labelTint
			: DirectX::SimpleMath::Vector4(0.82f, 0.52f, 0.45f, 1.0f);
		const DirectX::SimpleMath::Vector4 textCol(activeTint.x, activeTint.y, activeTint.z, activeTint.w * effectiveAlpha);

		spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());
		m_font->DrawString(spriteBatch, wLabel.c_str(), DirectX::SimpleMath::Vector2(pos.x + 1.5f, pos.y + 1.5f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
		m_font->DrawString(spriteBatch, wLabel.c_str(), pos, textCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
		spriteBatch->End();
	}

	nlohmann::json InteractableSpawnerComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["PrefabPath"] = m_prefabPath;
		data["SpawnPointName"] = m_spawnPointName;
		data["SpawnOffset"] = { m_spawnOffset.x, m_spawnOffset.y, m_spawnOffset.z };
		data["PromptLabel"] = m_promptLabel;
		data["FullLabel"] = m_fullLabel;
		data["SpriteFontPath"] = m_spriteFontPath;
		data["InteractRadius"] = m_interactRadius;
		data["PromptRadius"] = m_promptRadius;
		data["MaxActiveSpawns"] = m_maxActiveSpawns;
		data["CooldownSeconds"] = m_cooldownSeconds;
		data["ScaleMultiplier"] = m_scaleMultiplier;
		data["SpawnMaxHealth"] = m_spawnMaxHealth;
		data["AIProfile"] = static_cast<int>(m_aiProfile);
		data["OutgoingDamageMultiplier"] = m_outgoingDamageMultiplier;
		data["NonLethalOutgoing"] = m_nonLethalOutgoing;
		data["AggroRange"] = m_aggroRange;
		data["Enabled"] = m_enabled;
		data["LabelWorldOffset"] = { m_labelWorldOffset.x, m_labelWorldOffset.y, m_labelWorldOffset.z };
		data["LabelTint"] = { m_labelTint.x, m_labelTint.y, m_labelTint.z, m_labelTint.w };
		return data;
	}

	void InteractableSpawnerComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		if (data.contains("PrefabPath")) m_prefabPath = data["PrefabPath"].get<std::string>();
		if (data.contains("SpawnPointName")) m_spawnPointName = data["SpawnPointName"].get<std::string>();
		if (data.contains("SpawnOffset") && data["SpawnOffset"].is_array() && data["SpawnOffset"].size() == 3)
		{
			m_spawnOffset = DirectX::SimpleMath::Vector3(
				data["SpawnOffset"][0].get<float>(),
				data["SpawnOffset"][1].get<float>(),
				data["SpawnOffset"][2].get<float>()
			);
		}
		if (data.contains("PromptLabel")) m_promptLabel = data["PromptLabel"].get<std::string>();
		if (data.contains("FullLabel")) m_fullLabel = data["FullLabel"].get<std::string>();
		if (data.contains("SpriteFontPath")) m_spriteFontPath = data["SpriteFontPath"].get<std::string>();
		if (data.contains("InteractRadius")) m_interactRadius = (std::max)(2.0f, data["InteractRadius"].get<float>());
		if (data.contains("PromptRadius")) m_promptRadius = (std::max)(m_interactRadius, data["PromptRadius"].get<float>());
		if (data.contains("MaxActiveSpawns")) m_maxActiveSpawns = (std::max)(0, data["MaxActiveSpawns"].get<int>());
		if (data.contains("CooldownSeconds")) m_cooldownSeconds = (std::max)(0.1f, data["CooldownSeconds"].get<float>());
		if (data.contains("ScaleMultiplier")) m_scaleMultiplier = (std::max)(0.1f, data["ScaleMultiplier"].get<float>());
		if (data.contains("SpawnMaxHealth")) m_spawnMaxHealth = (std::max)(1.0f, data["SpawnMaxHealth"].get<float>());
		if (data.contains("AIProfile")) m_aiProfile = static_cast<EnemyAIProfile>(data["AIProfile"].get<int>());
		if (data.contains("OutgoingDamageMultiplier")) m_outgoingDamageMultiplier = data["OutgoingDamageMultiplier"].get<float>();
		if (data.contains("NonLethalOutgoing")) m_nonLethalOutgoing = data["NonLethalOutgoing"].get<bool>();
		if (data.contains("AggroRange")) m_aggroRange = (std::max)(10.0f, data["AggroRange"].get<float>());
		if (data.contains("Enabled")) m_enabled = data["Enabled"].get<bool>();
		if (data.contains("LabelWorldOffset") && data["LabelWorldOffset"].is_array() && data["LabelWorldOffset"].size() == 3)
		{
			m_labelWorldOffset = DirectX::SimpleMath::Vector3(
				data["LabelWorldOffset"][0].get<float>(),
				data["LabelWorldOffset"][1].get<float>(),
				data["LabelWorldOffset"][2].get<float>()
			);
		}
		if (data.contains("LabelTint") && data["LabelTint"].is_array() && data["LabelTint"].size() == 4)
		{
			m_labelTint = DirectX::SimpleMath::Vector4(
				data["LabelTint"][0].get<float>(),
				data["LabelTint"][1].get<float>(),
				data["LabelTint"][2].get<float>(),
				data["LabelTint"][3].get<float>()
			);
		}
	}

#if HEIN_WITH_EDITOR
	void InteractableSpawnerComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (ImGui::CollapsingHeader("InteractableSpawnerComponent", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox("Enabled", &m_enabled);
			ImGui::InputText("Prefab Path", &m_prefabPath);
			ImGui::InputText("Spawn Point Name", &m_spawnPointName);
			ImGui::DragFloat3("Fallback Spawn Offset", &m_spawnOffset.x, 0.5f);
			ImGui::InputText("Prompt Label", &m_promptLabel);
			ImGui::InputText("Full Label", &m_fullLabel);
			ImGui::DragFloat("Interact Radius", &m_interactRadius, 0.5f, 2.0f, 150.0f);
			ImGui::DragFloat("Prompt Radius", &m_promptRadius, 0.5f, m_interactRadius, 250.0f);
			ImGui::DragInt("Max Active Spawns (0=Unlimited)", &m_maxActiveSpawns, 0.2f, 0, 20);
			ImGui::DragFloat("Cooldown (s)", &m_cooldownSeconds, 0.05f, 0.1f, 30.0f);
			ImGui::DragFloat("Spawn Max Health", &m_spawnMaxHealth, 1.0f, 1.0f, 5000.0f);
			ImGui::DragFloat("Outgoing Damage Mult", &m_outgoingDamageMultiplier, 0.05f, 0.05f, 5.0f);
			ImGui::Checkbox("Non-Lethal Outgoing", &m_nonLethalOutgoing);
			ImGui::DragFloat("Aggro Range", &m_aggroRange, 2.0f, 10.0f, 600.0f);
			ImGui::DragFloat3("Label World Offset", &m_labelWorldOffset.x, 0.5f);
			ImGui::ColorEdit4("Label Tint", &m_labelTint.x);
			ImGui::Text("Live Spawns: %d", m_liveSpawnCount);
		}
	}
#else
	void InteractableSpawnerComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
