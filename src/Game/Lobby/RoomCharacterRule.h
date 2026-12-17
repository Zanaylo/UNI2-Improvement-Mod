#pragma once

#include <vector>

namespace RoomCharacterRule
{
	constexpr int kColourParts = 6;

	struct Pick
	{
		int character;
		int colour;
		int colourParts[kColourParts];
	};

	bool Replace(Pick& pick, const std::vector<int>& roster);

	bool Hides(int character, const std::vector<int>& shipped, bool sharedByRoom);

	void StandIn(Pick& pick, const std::vector<int>& roster);
}
