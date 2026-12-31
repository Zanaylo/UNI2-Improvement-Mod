#pragma once

#include "Game/Rulesets/Ruleset.h"

namespace BossPick
{
	bool Install();

	bool IsOffered(int side);
	bool IsPicking(int side);
	bool IsSelectionOver();
	bool IsOn(int side);

	Ruleset PickedRuleset();
}
