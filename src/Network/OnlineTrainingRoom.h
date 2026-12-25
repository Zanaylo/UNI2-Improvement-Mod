#pragma once

#include "Network/NetLink.h"

#include <cstdint>

namespace OnlineTrainingRoom
{
	bool Install();
	bool IsLive();

	void Tick(const NetLink::Snapshot& snapshot);

	bool IsTrainingRoom();
	bool IsSearchOwnerTraining(uint64_t ownerSteamId);
	uint64_t LocalSteamId();
	uint64_t LobbyOwnerSteamId();
}
