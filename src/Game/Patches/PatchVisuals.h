#pragma once

#include "Game/Battle/BalanceRules.h"

#include <string>

namespace PatchVisuals
{
	struct Choice
	{
		bool oldEffects = true;
		bool oldHud = true;
		bool uni1Effects = false;
		bool uni1Hud = false;
		BalanceRules::Ruleset uni1Version = BalanceRules::Ruleset::Clr;

		bool DressesUni2() const { return uni1Effects || uni1Hud; }
	};

	bool Keeps(const std::string& key, const Choice& choice);

	std::string Replacement(const std::string& key, const Choice& choice);

	BalanceRules::Ruleset Uni1Version(BalanceRules::Ruleset saved);
	std::string GameKey(const std::string& path);
	std::string Uni1Look(const std::string& key, const Choice& choice);
}
