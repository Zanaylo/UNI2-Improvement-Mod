#include "D3D9/FrameList/FighterPrediction.h"

namespace FrameList {

namespace {

constexpr int32_t kLastFrozenTick = 1;
constexpr int32_t kGround = 0;
constexpr int32_t kSteadyShare = 4;

int32_t Distance(int32_t a, int32_t b)
{
	return a > b ? a - b : b - a;
}

int32_t SteadyStep(int32_t earlier, int32_t before, int32_t now)
{
	const int32_t step = now - before;
	const int32_t previous = before - earlier;
	return Distance(step, previous) * kSteadyShare <= Distance(step, 0) ? step : 0;
}

int32_t Fall(const FighterSample& now)
{
	const int32_t y = now.y + now.velocityY;
	return y > kGround ? kGround : y;
}

int32_t Extrapolated(int32_t before, int32_t now)
{
	return now + (now - before);
}

}

// Waldstein's walk moves 40 px on one tick out of three; carrying that stride forward put him 40 px off, so only a step that repeats is carried.
FighterPoint PredictSteady(const FighterSample& earlier, const FighterSample& before, const FighterSample& now)
{
	if (now.hitstop > kLastFrozenTick)
		return { now.x, now.y };

	return { now.x + SteadyStep(earlier.x, before.x, now.x), Fall(now) };
}

FighterPoint PredictLinear(const FighterSample& before, const FighterSample& now)
{
	return { Extrapolated(before.x, now.x), Extrapolated(before.y, now.y) };
}

FighterPoint PredictFromSimulation(const FighterSample& before, const FighterSample& now)
{
	if (now.hitstop > kLastFrozenTick)
		return { now.x, now.y };

	return { Extrapolated(before.x, now.x), Fall(now) };
}

}
