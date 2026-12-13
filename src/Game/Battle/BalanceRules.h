#pragma once

namespace BalanceRules
{
	enum class Ruleset
	{
		Uni2 = 0,
		Clr,
		Uniel
	};

	struct Rule
	{
		const char* id;
		const char* name;
		const char* detail;
		int since;
	};

	bool Install();

	int Count();
	const Rule* Get(int index);
	bool IsActive(int index);

	Ruleset ParseRuleset(const char* text);
	const char* RulesetName(Ruleset ruleset);
	const char* RulesetDisplayName(Ruleset ruleset);
	bool RulesetHasCharacter(Ruleset ruleset, int charaId);
	int ExpectedRosterCount(Ruleset ruleset, int installedCount);

	Ruleset ActiveRuleset();
	void SetProfile(Ruleset ruleset, int version);
	void SetVersion(int version);
	void Release();

	void OnFrame();

	const char* StatusText();
}
