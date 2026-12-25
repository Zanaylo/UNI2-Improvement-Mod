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

	enum class Reason
	{
		None,
		NotShared,
		NotInPatch
	};

	struct Standing
	{
		bool sharedByRoom;
		bool inPatch;
		bool decidedHere;
	};

	bool Replace(Pick& pick, const std::vector<int>& roster);

	bool Hides(int character, const std::vector<int>& shipped, bool sharedByRoom);

	Reason Judge(int character, const std::vector<int>& shipped, const Standing& standing);

	void StandIn(Pick& pick, const std::vector<int>& roster);
}
