#pragma once

#include <cstdint>

namespace FrameList
{
	struct FighterSample
	{
		int32_t x;
		int32_t y;
		int32_t velocityY;
		int32_t hitstop;
	};

	struct FighterPoint
	{
		int32_t x;
		int32_t y;
	};

	FighterPoint PredictLinear(const FighterSample& before, const FighterSample& now);
	FighterPoint PredictFromSimulation(const FighterSample& before, const FighterSample& now);
	FighterPoint PredictSteady(const FighterSample& earlier, const FighterSample& before, const FighterSample& now);
}
