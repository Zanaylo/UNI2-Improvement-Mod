#pragma once

namespace RoundEndRule
{
	struct Round
	{
		int phase;
		int framesHeld;
	};

	constexpr bool IsDecided(const Round& round)
	{
		return round.phase == 0 && round.framesHeld != 0;
	}
}
