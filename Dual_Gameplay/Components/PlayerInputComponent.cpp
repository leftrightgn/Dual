#include "pch.h"
#include "PlayerInputComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Framework/GameContext.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include "../../External/Engine/Message/Message.h"
#include "../../External/Engine/Message/Messenger.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/EquipmentLoadoutComponent.h"

namespace HEIN
{
HEIN::PlayerInputComponent::PlayerInputComponent(
	Actor* owner, 
	ActorManager* actorManager
)
	: HEIN::IComponent(owner)
	, m_actorManager(actorManager)
{
}

HEIN::PlayerInputComponent::~PlayerInputComponent()
{
	if (Messenger* msg = Messenger::GetInstance())
	{
		msg->UnRegisterObserver(this);
	}
}

void HEIN::PlayerInputComponent::Start()
{
	m_blackboard = m_owner ? m_owner->GetComponent<HEIN::CombatBlackBoard>() : nullptr;
	m_stateMachine = m_owner ? m_owner->GetComponent<HEIN::CombatStateMachineComponent>() : nullptr;
	if (Messenger* msg = Messenger::GetInstance())
	{
		msg->Register(m_owner->GetID(), this);
	}
}

void HEIN::PlayerInputComponent::ProcessInput(const GameContext& gameContext)
{
	if (!m_owner || !m_owner->IsActive() || !m_inputEnabled) return;
	if (!m_blackboard && m_owner) m_blackboard = m_owner->GetComponent<HEIN::CombatBlackBoard>();
	if (m_actorManager == nullptr || m_blackboard == nullptr) return;
	HEIN::CameraController* cameraController = gameContext.mainCamera;
	if (m_blackboard != nullptr)
	{
		// Get logical movement directly from the manager
		DirectX::SimpleMath::Vector3 localInput = m_localInput;
		DirectX::SimpleMath::Vector3 worldIntent = DirectX::SimpleMath::Vector3::Zero;

		if (cameraController != nullptr)
		{
			// Project movement onto camera view plane (camera-relative movement)
			DirectX::SimpleMath::Matrix view = cameraController->GetView();
			DirectX::SimpleMath::Matrix invView = view.Invert();

			DirectX::SimpleMath::Vector3 camForward = invView.Forward();
			camForward.y = 0.0f;
			if (camForward.LengthSquared() > 0.0001f) camForward.Normalize();

			DirectX::SimpleMath::Vector3 camRight = invView.Right();
			camRight.y = 0.0f;
			if (camRight.LengthSquared() > 0.0001f) camRight.Normalize();

			worldIntent = (camForward * localInput.z) + (camRight * localInput.x);
		}
		else
		{
			worldIntent = localInput;
		}
		
		if (worldIntent.LengthSquared() > 0) worldIntent.Normalize();
		m_blackboard->moveIntent = worldIntent;

		bool isCameraLocked = false;
		const auto* ownerSkinned = m_owner ? m_owner->GetComponent<HEIN::SkinnedModelComponent>() : nullptr;
		const bool isGhost = (ownerSkinned && ownerSkinned->IsGhostMode());
		if (m_owner && !isGhost &&
			cameraController != nullptr && cameraController->GetCurrentCameraType() == HEIN::CameraType::LockOn)
		{
			isCameraLocked = true;
			if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(cameraController->GetCurrentCameraMode()))
			{
				HEIN::ActorID lockedId = lockOn->GetTargetID();
				m_blackboard->lockedTargetID = lockedId;
				if (auto* tracking = m_owner->GetComponent<HEIN::FactionComponent>())
				{
					tracking->SetLockedOn(true);
					tracking->SetTargetID(lockedId);
				}
			}
		}
		else
		{
			m_blackboard->lockedTargetID = HEIN::INVALID_ACTOR_ID;
			m_blackboard->dirToTarget = DirectX::SimpleMath::Vector3::Zero;
			if (m_owner)
			{
				if (auto* tracking = m_owner->GetComponent<HEIN::FactionComponent>())
				{
					tracking->SetLockedOn(false);
					tracking->SetTargetID(HEIN::INVALID_ACTOR_ID);
				}
			}
		}
		m_blackboard->isLockedOn = isCameraLocked;

		m_blackboard->localMoveIntent = localInput;
		// Gate sprinting on actual movement input so pressing Shift while standing still stays in Idle.
		const bool hasMoveInput = (localInput.LengthSquared() > 0.01f);
		m_blackboard->isSprinting = m_isSprinting && hasMoveInput;

		m_localInput = DirectX::SimpleMath::Vector3::Zero;
	}
}

void HEIN::PlayerInputComponent::OnMessageAccepted(Message::MessageID messageID)
{
	if (!m_owner || !m_owner->IsActive() || !m_inputEnabled) return;
	if (messageID == Message::PLAYER_TOGGLE_MODEL)
	{
		if (m_owner != nullptr)
		{
			m_owner->ToggleSkinnedModel();
		}
		return;
	}

	if (!m_blackboard && m_owner)
	{
		m_blackboard = m_owner->GetComponent<HEIN::CombatBlackBoard>();
	}
	if (auto* loadout = m_owner ? m_owner->GetComponent<HEIN::EquipmentLoadoutComponent>() : nullptr)
	{
		switch (messageID)
		{
		case Message::PLAYER_SLOT_CYCLE_UP:    loadout->CycleChannel("Spells"); return;
		case Message::PLAYER_SLOT_RESET_UP:    loadout->ResetChannelToFirst("Spells"); return;
		case Message::PLAYER_SLOT_CYCLE_DOWN:  loadout->CycleChannel("Items"); return;
		case Message::PLAYER_SLOT_RESET_DOWN:  loadout->ResetChannelToFirst("Items"); return;
		case Message::PLAYER_SLOT_CYCLE_LEFT:  loadout->CycleChannel("LeftHand"); return;
		case Message::PLAYER_SLOT_CYCLE_RIGHT: loadout->CycleChannel("RightHand"); return;
		case Message::PLAYER_SLOT_ACTIVATE:    loadout->ActivateChannel("Items"); return;
		case Message::PLAYER_SLOT_SELECT_1:    loadout->SelectChannelIndex("Spells", 0); return;
		case Message::PLAYER_SLOT_SELECT_2:    loadout->SelectChannelIndex("Spells", 1); return;
		case Message::PLAYER_SLOT_SELECT_3:    loadout->SelectChannelIndex("Spells", 2); return;
		case Message::PLAYER_SLOT_SELECT_4:    loadout->SelectChannelIndex("Spells", 3); return;
		default: break;
		}
	}
	else if (m_blackboard != nullptr)
	{
		switch (messageID)
		{
		case Message::PLAYER_SLOT_CYCLE_UP:  m_blackboard->CycleActiveSpell(); return;
		case Message::PLAYER_SLOT_RESET_UP:  m_blackboard->ResetSpellSlot(); return;
		case Message::PLAYER_SLOT_SELECT_1:  m_blackboard->SelectSpellSlot(0); return;
		case Message::PLAYER_SLOT_SELECT_2:  m_blackboard->SelectSpellSlot(1); return;
		case Message::PLAYER_SLOT_SELECT_3:  m_blackboard->SelectSpellSlot(2); return;
		case Message::PLAYER_SLOT_SELECT_4:  m_blackboard->SelectSpellSlot(3); return;
		default: break;
		}
	}

	// Accumulate local directional inputs from messages
	switch (messageID)
	{
	case Message::PLAYER_MOVE_FORWARD:  m_localInput.z += 1.0f; break;
	case Message::PLAYER_MOVE_BACKWARD: m_localInput.z -= 1.0f; break;
	case Message::PLAYER_MOVE_LEFT:     m_localInput.x -= 1.0f; break;
	case Message::PLAYER_MOVE_RIGHT:    m_localInput.x += 1.0f; break;
	case Message::PLAYER_STOP_MOVEMENT: m_localInput = DirectX::SimpleMath::Vector3::Zero; break;
	case Message::PLAYER_SPRINT_START:  m_isSprinting = true;  return;
	case Message::PLAYER_SPRINT_STOP:   m_isSprinting = false; return;
	}

	if (!m_stateMachine && m_owner)
	{
		m_stateMachine = m_owner->GetComponent<HEIN::CombatStateMachineComponent>();
	}
	if (m_stateMachine != nullptr)
	{
		m_stateMachine->OnMessageAccepted(messageID);
	}
}

#if HEIN_WITH_EDITOR
void HEIN::PlayerInputComponent::OnInspectorGUI(GameContext& /*gameContext*/)
{
	if (ImGui::CollapsingHeader("PlayerInputComponent", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::Text("Input Mode: Active Player Controller");
		ImGui::Text("Blackboard: %s", m_blackboard ? "Connected" : "Disconnected");
		ImGui::Text("Local Intent: (%.2f, %.2f, %.2f)", m_localInput.x, m_localInput.y, m_localInput.z);
	}
}
#else
void HEIN::PlayerInputComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
} // namespace HEIN
