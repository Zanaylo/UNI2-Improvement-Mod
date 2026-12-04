#include "Game/Audio/SeVolume.h"

#include "Core/utils.h"
#include "Game/Audio/PcmGain.h"
#include "Game/Engine/GameOffsets.h"

#include <cstdint>

namespace {

constexpr float kUnmeasuredLevel = 1.0f;

bool TryReadGameDword(uintptr_t rva, uint32_t& outValue)
{
	return TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), outValue);
}

}

float SeVolume::Level()
{
	if (!IsMeasuredGameBuild())
		return kUnmeasuredLevel;

	uint32_t volume = 0;
	uint32_t muted = 0;

	if (!TryReadGameDword(GameOffsets::kSeVolume, volume) || !TryReadGameDword(GameOffsets::kSoundMuted, muted))
		return kUnmeasuredLevel;

	return PcmGain::Level(volume, muted != 0);
}

float SeVolume::GainFor(float requested)
{
	return PcmGain::GameCurve(Level() * requested);
}
