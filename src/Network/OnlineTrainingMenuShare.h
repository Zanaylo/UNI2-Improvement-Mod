#pragma once

#include "Network/OnlineTrainingMenuView.h"

#include <cstdint>

namespace OnlineTrainingMenuShare
{
	void Reset();
	void Receive(const uint8_t* data, int size, uint64_t lobby);
	void OnFrame(uint64_t peer, uint64_t lobby);

	const OnlineTrainingMenuView::View* PeerMenu();
}
