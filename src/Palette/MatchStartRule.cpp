#include "Palette/MatchStartRule.h"

MatchStartRule::Start MatchStartRule::Decide(bool hasSlotFile, bool extendedSlots)
{
	if (hasSlotFile)
		return Start::SlotFile;

	if (extendedSlots)
		return Start::GamePick;

	return Start::Remembered;
}

MatchStartRule::Start MatchStartRule::DecideAfterReload(bool sameCharacter, bool hadFile, bool hasSlotFile)
{
	if (sameCharacter)
		return hadFile ? Start::Kept : Start::GamePick;

	return hasSlotFile ? Start::SlotFile : Start::Remembered;
}
