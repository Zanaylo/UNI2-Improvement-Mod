#pragma once

#include <cstdint>

namespace RoomSeat
{
	constexpr int kNone = -1;

	int Local();
	uint64_t SeatedSteamId(int seat);
}
