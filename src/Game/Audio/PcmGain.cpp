#include "Game/Audio/PcmGain.h"

#include "Game/Engine/GameOffsets.h"

#include <cmath>

namespace {

constexpr float kFullGain = 1.0f;
constexpr float kFullGainTolerance = 0.999f;
constexpr float kAudibleFloor = 0.0005f;
constexpr float kSampleMax = 32767.0f;
constexpr float kSampleMin = -32768.0f;

// 0x12240 sets the DirectSound volume to 3320 * log10(level) millibels, which is amplitude level^1.66.
constexpr double kGameCurveExponent = 3320.0 / 2000.0;

short Scaled(short sample, float gain)
{
	const float scaled = static_cast<float>(sample) * gain;

	if (scaled >= kSampleMax)
		return static_cast<short>(kSampleMax);

	if (scaled <= kSampleMin)
		return static_cast<short>(kSampleMin);

	return static_cast<short>(std::lround(scaled));
}

}

float PcmGain::Level(uint32_t engineVolume, bool muted)
{
	if (muted)
		return 0.0f;

	if (engineVolume >= GameOffsets::kSeVolumeFull)
		return kFullGain;

	return static_cast<float>(engineVolume) / static_cast<float>(GameOffsets::kSeVolumeFull);
}

float PcmGain::GameCurve(float level)
{
	if (level <= 0.0f)
		return 0.0f;

	if (level >= kFullGain)
		return kFullGain;

	return static_cast<float>(std::pow(static_cast<double>(level), kGameCurveExponent));
}

bool PcmGain::IsSilent(float gain)
{
	return gain <= kAudibleFloor;
}

void PcmGain::Apply(std::vector<short>& samples, float gain)
{
	if (gain >= kFullGainTolerance)
		return;

	for (short& sample : samples)
		sample = Scaled(sample, gain);
}
