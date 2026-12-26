#pragma once

#include "Game/Battle/BalanceRules.h"

namespace BossPick
{
	bool Install();

	bool IsOffered(int side);
	bool IsPicking(int side);
	bool IsSelectionOver();
	bool IsOn(int side);

	BalanceRules::Ruleset PickedRuleset();
}
