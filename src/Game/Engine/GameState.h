#pragma once

#include <cstdint>

namespace GameState
{
	int GetBattleMode();
	int GetTrainingFlag();
	bool IsTrainingBattle();
	bool IsPracticeBattle();

	bool IsInMatch();

	bool IsSingleMode();

	bool IsNetworkSelection();

	bool IsBattleTicking();

	bool AllowsTrainingTools();
	bool AllowsTrainingOverlays();

	bool AllowsPalettes();

	bool IsSimulating();

	int GetLoadedCharacter(int side);
}
