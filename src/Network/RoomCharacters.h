#pragma once

#include "Network/NetLink.h"

namespace RoomCharacters
{
	void Tick(const NetLink::Snapshot& snapshot);

	bool SharedByRoom(int character);
}
