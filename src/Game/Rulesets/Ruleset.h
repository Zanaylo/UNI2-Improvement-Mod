#pragma once

enum class Ruleset
{
	Uni2 = 0,
	Clr,
	Uniel,
	St,
	Arcade
};

namespace Rulesets
{
	Ruleset Parse(const char* text);
	Ruleset FromRoster(bool hasChaos, bool hasWagner, bool hasLondrekia);
	const char* Name(Ruleset ruleset);
	const char* DisplayName(Ruleset ruleset);
	const char* ShortName(Ruleset ruleset);
	bool HasCharacter(Ruleset ruleset, int charaId);
	int RosterCount(Ruleset ruleset, int installedCount);
}
