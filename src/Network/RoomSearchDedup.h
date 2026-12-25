#pragma once

#include <cstdint>

namespace RoomSearchDedup
{
	struct Entry
	{
		uint64_t lobbyId = 0;
		uint64_t ownerSteamId = 0;
		int memberCount = 0;
	};

	bool Install();
	int SelectUnique(const Entry* entries, int count, bool* outKeep);
	int GetRemovedCount();
}
