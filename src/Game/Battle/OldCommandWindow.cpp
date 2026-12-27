#include "Game/Battle/OldCommandWindow.h"

#include "Game/Battle/CodeVariant.h"
#include "Game/Battle/OldCommandWindowRule.h"
#include "Game/Engine/GameOffsets.h"

void OldCommandWindow::SetOlderGame(bool olderGame)
{
	CodeVariant::SetOlderGame("OldCommandWindow table", GameOffsets::kSiteCommandTableWindow,
		OldCommandWindowRule::kCommandTable, olderGame);
	CodeVariant::SetOlderGame("OldCommandWindow script", GameOffsets::kSiteCommandScriptWindow,
		OldCommandWindowRule::kScriptCheck, olderGame);
}
