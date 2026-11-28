#include "pch.h"
#include "PlayerInputComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Common/GameplayMessages.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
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

void HEIN::PlayerInputComponent::BroadcastInputActions(const GameContext& gameContext)
{
	if (!m_owner || !m_owner->IsActive() || !m_inputEnabled) return;
	Messenger* messenger = Messenger::GetInstance();
	if (!messenger) return;

	const ActorID actorID = m_owner->GetID();
	bool isMoving = false;
	if (InputManager::IsActionDown(gameContext, InputAction::MoveForward))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_MOVE_FORWARD);
		isMoving = true;
	}
	if (InputManager::IsActionDown(gameContext, InputAction::MoveBackward))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_MOVE_BACKWARD);
		isMoving = true;
	}
	if (InputManager::IsActionDown(gameContext, InputAction::MoveLeft))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_MOVE_LEFT);
		isMoving = true;
	}
	if (InputManager::IsActionDown(gameContext, InputAction::MoveRight))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_MOVE_RIGHT);
		isMoving = true;
	}
	if (!isMoving)
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_STOP_MOVEMENT);
	}

	if (InputManager::IsActionDown(gameContext, InputAction::Sprint))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_SPRINT_START);
	}
	else
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_SPRINT_STOP);
	}

	if (InputManager::WasActionPressed(gameContext, InputAction::Attack))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_ACTION_ATTACK);
	}
	if (InputManager::WasActionPressed(gameContext, InputAction::Dodge))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_ACTION_DODGE);
	}
	if (InputManager::WasActionPressed(gameContext, InputAction::Block))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_ACTION_BLOCK);
	}
	else if (InputManager::WasActionReleased(gameContext, InputAction::Block))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_STOP_BLOCK);
	}
	if (InputManager::WasActionPressed(gameContext, InputAction::ToggleModel))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_TOGGLE_MODEL);
	}
	if (InputManager::WasActionPressed(gameContext, InputAction::Jump))
	{
		messenger->Notify(actorID, GameplayMessage::COMBAT_ACTION_JUMP);
	}

	const float dt = static_cast<float>(gameContext.timer.GetElapsedSeconds());
	const float safeDt = (dt > 0.0f && dt < 0.25f) ? dt : 0.016f;

	// Tap cycles a channel; holding >= 0.45s snaps immediately back to the first slot.
	auto dispatchTapOrHold = [&](InputAction action, float& timer, bool& fired, Message::MessageID tapMsg, Message::MessageID holdMsg)
	{
		if (InputManager::WasActionPressed(gameContext, action))
		{
			timer = 0.0f;
			fired = false;
		}
		if (InputManager::IsActionDown(gameContext, action))
		{
			timer += safeDt;
			if (!fired && timer >= 0.45f)
			{
				fired = true;
				messenger->Notify(actorID, holdMsg);
			}
		}
		if (InputManager::WasActionReleased(gameContext, action))
		{
			if (!fired)
			{
				messenger->Notify(actorID, tapMsg);
			}
			timer = 0.0f;
			fired = false;
		}
	};

	dispatchTapOrHold(InputAction::SlotCycleUp, m_cycleUpHoldTimer, m_cycleUpResetFired,
		GameplayMessage::COMBAT_SLOT_CYCLE_UP, GameplayMessage::COMBAT_SLOT_RESET_UP);
	dispatchTapOrHold(InputAction::SlotCycleDown, m_cycleDownHoldTimer, m_cycleDownResetFired,
		GameplayMessage::COMBAT_SLOT_CYCLE_DOWN, GameplayMessage::COMBAT_SLOT_RESET_DOWN);

	if (InputManager::WasActionPressed(gameContext, InputAction::SlotCycleLeft)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_CYCLE_LEFT);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotCycleRight)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_CYCLE_RIGHT);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotActivate)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_ACTIVATE);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotSelect1)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_SELECT_1);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotSelect2)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_SELECT_2);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotSelect3)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_SELECT_3);
	if (InputManager::WasActionPressed(gameContext, InputAction::SlotSelect4)) messenger->Notify(actorID, GameplayMessage::COMBAT_SLOT_SELECT_4);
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

		auto* ownerFaction = m_owner ? m_owner->GetComponent<HEIN::FactionComponent>() : nullptr;
		const bool isNonCombatObserver = (ownerFaction && !ownerFaction->IsTargetable() && ownerFaction->GetHostileMask() == 0u);
		if (m_owner && !isNonCombatObserver &&
			cameraController != nullptr && cameraController->GetCurrentCameraType() == HEIN::CameraType::LockOn)
		{
			if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(cameraController->GetCurrentCameraMode()))
			{
				HEIN::ActorID lockedId = lockOn->GetTargetID();
				if (ownerFaction)
				{
					ownerFaction->SetLockedOn(true);
					ownerFaction->SetTargetID(lockedId);
					ownerFaction->RefreshTargetDirectionAndDistance();
				}
			}
		}
		else if (ownerFaction)
		{
			ownerFaction->SetLockedOn(false);
			ownerFaction->SetTargetID(HEIN::INVALID_ACTOR_ID);
		}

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
	if (messageID == GameplayMessage::COMBAT_TOGGLE_MODEL)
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
		case GameplayMessage::COMBAT_SLOT_CYCLE_UP:    loadout->CycleChannel("Spells"); return;
		case GameplayMessage::COMBAT_SLOT_RESET_UP:    loadout->ResetChannelToFirst("Spells"); return;
		case GameplayMessage::COMBAT_SLOT_CYCLE_DOWN:  loadout->CycleChannel("Items"); return;
		case GameplayMessage::COMBAT_SLOT_RESET_DOWN:  loadout->ResetChannelToFirst("Items"); return;
		case GameplayMessage::COMBAT_SLOT_CYCLE_LEFT:  loadout->CycleChannel("LeftHand"); return;
		case GameplayMessage::COMBAT_SLOT_CYCLE_RIGHT: loadout->CycleChannel("RightHand"); return;
		case GameplayMessage::COMBAT_SLOT_ACTIVATE:    loadout->ActivateChannel("Items"); return;
		case GameplayMessage::COMBAT_SLOT_SELECT_1:    loadout->SelectChannelIndex("Spells", 0); return;
		case GameplayMessage::COMBAT_SLOT_SELECT_2:    loadout->SelectChannelIndex("Spells", 1); return;
		case GameplayMessage::COMBAT_SLOT_SELECT_3:    loadout->SelectChannelIndex("Spells", 2); return;
		case GameplayMessage::COMBAT_SLOT_SELECT_4:    loadout->SelectChannelIndex("Spells", 3); return;
		default: break;
		}
	}

	// Accumulate local directional inputs from messages
	switch (messageID)
	{
	case GameplayMessage::COMBAT_MOVE_FORWARD:  m_localInput.z += 1.0f; break;
	case GameplayMessage::COMBAT_MOVE_BACKWARD: m_localInput.z -= 1.0f; break;
	case GameplayMessage::COMBAT_MOVE_LEFT:     m_localInput.x -= 1.0f; break;
	case GameplayMessage::COMBAT_MOVE_RIGHT:    m_localInput.x += 1.0f; break;
	case GameplayMessage::COMBAT_STOP_MOVEMENT: m_localInput = DirectX::SimpleMath::Vector3::Zero; break;
	case GameplayMessage::COMBAT_SPRINT_START:  m_isSprinting = true;  return;
	case GameplayMessage::COMBAT_SPRINT_STOP:   m_isSprinting = false; return;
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
