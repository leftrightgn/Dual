#pragma once
#include "../../External/Engine/Message/Message.h"

namespace HEIN
{
	// Actor-agnostic gameplay command IDs layered above the engine's USER_MESSAGE_START range.
	class GameplayMessage
	{
	public:
		static constexpr Message::MessageID COMBAT_MOVE_FORWARD = Message::USER_MESSAGE_START + 0;
		static constexpr Message::MessageID COMBAT_MOVE_BACKWARD = Message::USER_MESSAGE_START + 1;
		static constexpr Message::MessageID COMBAT_MOVE_RIGHT = Message::USER_MESSAGE_START + 2;
		static constexpr Message::MessageID COMBAT_MOVE_LEFT = Message::USER_MESSAGE_START + 3;
		static constexpr Message::MessageID COMBAT_STOP_MOVEMENT = Message::USER_MESSAGE_START + 4;

		static constexpr Message::MessageID COMBAT_ACTION_ATTACK = Message::USER_MESSAGE_START + 5;
		static constexpr Message::MessageID COMBAT_ACTION_HEAVY_ATTACK = Message::USER_MESSAGE_START + 6;
		static constexpr Message::MessageID COMBAT_ACTION_DODGE = Message::USER_MESSAGE_START + 7;
		static constexpr Message::MessageID COMBAT_ACTION_BLOCK = Message::USER_MESSAGE_START + 8;
		static constexpr Message::MessageID COMBAT_STOP_BLOCK = Message::USER_MESSAGE_START + 9;
		static constexpr Message::MessageID COMBAT_ACTION_JUMP = Message::USER_MESSAGE_START + 10;

		static constexpr Message::MessageID COMBAT_ENTER_STRAFE = Message::USER_MESSAGE_START + 11;
		static constexpr Message::MessageID COMBAT_EXIT_STRAFE = Message::USER_MESSAGE_START + 12;

		static constexpr Message::MessageID COMBAT_TOGGLE_MODEL = Message::USER_MESSAGE_START + 13;

		static constexpr Message::MessageID COMBAT_SLOT_CYCLE_UP = Message::USER_MESSAGE_START + 14;
		static constexpr Message::MessageID COMBAT_SLOT_RESET_UP = Message::USER_MESSAGE_START + 15;
		static constexpr Message::MessageID COMBAT_SLOT_CYCLE_DOWN = Message::USER_MESSAGE_START + 16;
		static constexpr Message::MessageID COMBAT_SLOT_RESET_DOWN = Message::USER_MESSAGE_START + 17;
		static constexpr Message::MessageID COMBAT_SLOT_CYCLE_LEFT = Message::USER_MESSAGE_START + 18;
		static constexpr Message::MessageID COMBAT_SLOT_CYCLE_RIGHT = Message::USER_MESSAGE_START + 19;
		static constexpr Message::MessageID COMBAT_SLOT_ACTIVATE = Message::USER_MESSAGE_START + 20;
		static constexpr Message::MessageID COMBAT_SLOT_SELECT_1 = Message::USER_MESSAGE_START + 21;
		static constexpr Message::MessageID COMBAT_SLOT_SELECT_2 = Message::USER_MESSAGE_START + 22;
		static constexpr Message::MessageID COMBAT_SLOT_SELECT_3 = Message::USER_MESSAGE_START + 23;
		static constexpr Message::MessageID COMBAT_SLOT_SELECT_4 = Message::USER_MESSAGE_START + 24;

		static constexpr Message::MessageID COMBAT_SPRINT_START = Message::USER_MESSAGE_START + 25;
		static constexpr Message::MessageID COMBAT_SPRINT_STOP = Message::USER_MESSAGE_START + 26;
	};
}
