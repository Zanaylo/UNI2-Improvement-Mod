#pragma once

#include "Training/Meter/ChargeMeter.h"

namespace ChargeReader
{
	struct PlayerState
	{
		int charaId;
		bool facingLeft;
		bool airborne;
		int slotCount;
		ChargeMeter::SlotState slots[ChargeMeter::kMaxSlots];
	};

	bool ReadPlayer(int player, PlayerState& out);
}
