#include "Game/Patches/PatchRoster.h"

#include "Game/Characters/CharaSlots.h"

namespace {

struct Arrival
{
	int character;
	int version;
};

// First archived build that ships data\chrNNN for each character added after launch.
constexpr Arrival kArrivals[] = {
	{ 20, 110 },
	{ 25, 121 },
	{ 26, 132 },
	{ 27, 140 },
};

}

bool PatchRoster::Has(BalanceRules::Ruleset ruleset, int version, int character)
{
	if (character < 0 || character == CharaSlots::kRandom)
		return true;

	if (ruleset != BalanceRules::Ruleset::Uni2)
		return BalanceRules::RulesetHasCharacter(ruleset, character);

	if (version <= 0)
		return true;

	for (const Arrival& arrival : kArrivals)
	{
		if (arrival.character == character)
			return version >= arrival.version;
	}

	return true;
}
