#pragma once

#include "Game/Rulesets/Ruleset.h"

#include <string>

namespace PatchVisuals
{
	struct Uni1Source
	{
		Ruleset version = Ruleset::Clr;
		bool unfixed = false;

		bool operator==(const Uni1Source& other) const { return version == other.version && unfixed == other.unfixed; }
	};

	struct Choice
	{
		bool oldEffects = true;
		bool oldHud = true;
		bool uni1Effects = false;
		bool uni1Hud = false;
		Uni1Source uni1Source;

		bool DressesUni2() const { return uni1Effects || uni1Hud; }
	};

	bool Keeps(const std::string& key, const Choice& choice);

	std::string Replacement(const std::string& key, const Choice& choice);

	Uni1Source ParseUni1Source(const std::string& saved);
	std::string Uni1SourceName(const Uni1Source& source);
	std::string GameKey(const std::string& path);
	std::string Uni1Look(const std::string& key, const Choice& choice);
	std::string UnfixedUni1Look(const std::string& key, const Choice& choice);
}
