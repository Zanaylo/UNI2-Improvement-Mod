#pragma once

#include "Game/Audio/SoundSituations.h"

#include <string>
#include <vector>

namespace VoicePairing
{
	struct Line
	{
		std::string number;
		std::string words;
		SoundSituations::Uses uses;
	};

	std::vector<int> Match(const std::vector<Line>& ours, const std::vector<Line>& theirs);
}
