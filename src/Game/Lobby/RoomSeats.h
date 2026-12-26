#pragma once

#include <cstdint>

namespace RoomSeats
{
	uint16_t MemberAt(int seat);
	uint16_t LocalMember();
	uint16_t Owner();
	uint64_t SteamIdOf(uint16_t member);
}
