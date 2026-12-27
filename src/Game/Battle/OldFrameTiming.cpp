#include "Game/Battle/OldFrameTiming.h"

#include "Game/Battle/CodeVariant.h"
#include "Game/Battle/OldFrameTimingRule.h"
#include "Game/Engine/GameOffsets.h"

void OldFrameTiming::SetOlderGame(bool olderGame)
{
	CodeVariant::SetOlderGame("OldFrameTiming", GameOffsets::kSiteFrameAdvanceExit,
		OldFrameTimingRule::kFrameAdvanceExit, olderGame);
}
