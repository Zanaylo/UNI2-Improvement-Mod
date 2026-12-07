#include "Palette/MatchStartRule.h"

MatchStartRule::Start MatchStartRule::Decide(bool hasSlotFile, bool extendedSlots)
{
	if (hasSlotFile)
		return Start::SlotFile;

	if (extendedSlots)
		return Start::GamePick;

	return Start::Remembered;
}
