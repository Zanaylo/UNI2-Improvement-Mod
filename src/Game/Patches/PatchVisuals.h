#pragma once

#include <string>

namespace PatchVisuals
{
	struct Choice
	{
		bool oldEffects = true;
		bool oldHud = true;
		bool uni1Effects = false;
		bool uni1Hud = false;

		bool DressesUni2() const { return uni1Effects || uni1Hud; }
	};

	bool Keeps(const std::string& key, const Choice& choice);

	std::string Replacement(const std::string& key, const Choice& choice);

	std::string GameKey(const std::string& path);
	std::string Uni1Look(const std::string& key, const Choice& choice);
}
