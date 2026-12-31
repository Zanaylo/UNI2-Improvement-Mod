#pragma once

#include "Game/Rulesets/EngineProfileTable.h"

namespace EngineProfile
{
	bool Apply(Ruleset ruleset, int version);
	void Release();

	Ruleset Active();

	const char* RuleName(EngineRule rule);
	bool IsOn(EngineRule rule);
	bool CanOverride();
	void Override(EngineRule rule, bool on);
	void Restore();

	void OnFrame();
}
