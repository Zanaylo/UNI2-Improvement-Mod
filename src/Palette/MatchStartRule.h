#pragma once

namespace MatchStartRule
{
	enum class Start
	{
		SlotFile,
		GamePick,
		Remembered
	};

	Start Decide(bool hasSlotFile, bool extendedSlots);
}
