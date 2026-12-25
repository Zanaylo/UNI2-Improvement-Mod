#pragma once

namespace MatchStartRule
{
	enum class Start
	{
		SlotFile,
		GamePick,
		Remembered,
		Kept
	};

	Start Decide(bool hasSlotFile, bool extendedSlots);
	Start DecideAfterReload(bool sameCharacter, bool hadFile, bool hasSlotFile);
}
