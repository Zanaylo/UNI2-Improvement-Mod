#pragma once

#include "Game/Lobby/RoomCharacterRule.h"

namespace RoomCharacter
{
	struct Held
	{
		bool restore;
		RoomCharacterRule::Pick pick;
	};

	Held HoldOutgoing(void* record);
	void Release(void* record, const Held& held);

	void HoldIncoming(void* record);
}
