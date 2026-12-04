#pragma once

#include <cstdint>
#include <vector>

namespace PcmGain
{
	float Level(uint32_t engineVolume, bool muted);
	float GameCurve(float level);
	bool IsSilent(float gain);

	void Apply(std::vector<short>& samples, float gain);
}
