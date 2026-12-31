#include "Game/Rulesets/Ruleset.h"

#include <cstring>

namespace {

struct Legacy
{
	Ruleset ruleset;
	const char* name;
	const char* displayName;
	const char* shortName;
	int rosterCount;
};

constexpr Legacy kLegacy[] = {
	{ Ruleset::Clr, "clr", "UNI1 [cl-r]", "UNICLR", 21 },
	{ Ruleset::St, "st", "UNI1 [st]", "UNIST", 20 },
	{ Ruleset::Uniel, "uniel", "UNIEL", "UNIEL", 16 },
	{ Ruleset::Arcade, "arcade", "UNIB (Arcade)", "UNIB", 15 },
};

constexpr int kLastArcade = 11;
constexpr int kNanase = 12;
constexpr int kAkatsuki = 14;
constexpr int kLastUniel = 15;
constexpr int kEnkidu = 17;
constexpr int kLondrekia = 18;
constexpr int kMika = 21;
constexpr int kPhonon = 24;

const Legacy* Find(Ruleset ruleset)
{
	for (const Legacy& legacy : kLegacy)
	{
		if (legacy.ruleset == ruleset)
			return &legacy;
	}

	return nullptr;
}

}

Ruleset Rulesets::Parse(const char* text)
{
	if (text == nullptr)
		return Ruleset::Uni2;

	for (const Legacy& legacy : kLegacy)
	{
		if (_stricmp(text, legacy.name) == 0)
			return legacy.ruleset;
	}

	return Ruleset::Uni2;
}

Ruleset Rulesets::FromRoster(bool hasChaos, bool hasWagner, bool hasLondrekia)
{
	if (hasLondrekia)
		return Ruleset::Clr;

	if (hasWagner)
		return Ruleset::St;

	return hasChaos ? Ruleset::Uniel : Ruleset::Arcade;
}

const char* Rulesets::Name(Ruleset ruleset)
{
	const Legacy* const legacy = Find(ruleset);
	return legacy != nullptr ? legacy->name : "uni2";
}

const char* Rulesets::DisplayName(Ruleset ruleset)
{
	const Legacy* const legacy = Find(ruleset);
	return legacy != nullptr ? legacy->displayName : "UNI2";
}

const char* Rulesets::ShortName(Ruleset ruleset)
{
	const Legacy* const legacy = Find(ruleset);
	return legacy != nullptr ? legacy->shortName : "UNI2";
}

bool Rulesets::HasCharacter(Ruleset ruleset, int charaId)
{
	if (charaId < 0)
		return false;

	switch (ruleset)
	{
	case Ruleset::Arcade:
		return charaId <= kLastArcade || charaId == kNanase || charaId == kAkatsuki || charaId == kMika;
	case Ruleset::Uniel:
		return charaId <= kLastUniel;
	case Ruleset::St:
		return charaId <= kEnkidu || charaId == kMika || charaId == kPhonon;
	case Ruleset::Clr:
		return charaId <= kLondrekia || charaId == kMika || charaId == kPhonon;
	default:
		return true;
	}
}

int Rulesets::RosterCount(Ruleset ruleset, int installedCount)
{
	const Legacy* const legacy = Find(ruleset);
	return legacy != nullptr ? legacy->rosterCount : installedCount;
}
