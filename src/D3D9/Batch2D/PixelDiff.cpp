#include "D3D9/Batch2D/PixelDiff.h"

#include <cstdlib>

namespace Batch2D {

namespace {

constexpr uint32_t kChannels = 4;
constexpr uint32_t kColourChannels = 3;
constexpr uint32_t kNibbleChannels = 4;
constexpr uint32_t kNibbleBits = 4;
constexpr int kNibbleMask = 0xf;

uint32_t MostChannelDelta(const uint8_t* expected, const uint8_t* actual, uint32_t channels)
{
	uint32_t most = 0;

	for (uint32_t channel = 0; channel < channels; ++channel)
	{
		const uint32_t delta = static_cast<uint32_t>(abs(expected[channel] - actual[channel]));
		most = delta > most ? delta : most;
	}

	return most;
}

uint32_t MostNibbleDelta(uint16_t expected, uint16_t actual)
{
	uint32_t most = 0;

	for (uint32_t shift = 0; shift < kNibbleChannels * kNibbleBits; shift += kNibbleBits)
	{
		const int expectedChannel = (expected >> shift) & kNibbleMask;
		const int actualChannel = (actual >> shift) & kNibbleMask;
		const uint32_t delta = static_cast<uint32_t>(abs(expectedChannel - actualChannel));
		most = delta > most ? delta : most;
	}

	return most;
}

void Include(DiffResult& result, uint32_t x, uint32_t y)
{
	if (result.differing == 0)
	{
		result.left = result.right = x;
		result.top = result.bottom = y;
	}

	result.left = x < result.left ? x : result.left;
	result.right = x > result.right ? x : result.right;
	result.top = y < result.top ? y : result.top;
	result.bottom = y > result.bottom ? y : result.bottom;
	++result.differing;
}

}

DiffResult ComparePixels(const Image& expected, const Image& actual, bool withAlpha)
{
	DiffResult result = {};

	if (expected.width != actual.width || expected.height != actual.height)
		return result;

	result.comparable = true;
	const uint32_t channels = withAlpha ? kChannels : kColourChannels;

	for (uint32_t y = 0; y < expected.height; ++y)
	{
		const uint8_t* expectedRow = expected.bytes + y * expected.pitch;
		const uint8_t* actualRow = actual.bytes + y * actual.pitch;

		for (uint32_t x = 0; x < expected.width; ++x)
		{
			const uint32_t delta = MostChannelDelta(expectedRow + x * kChannels, actualRow + x * kChannels, channels);
			if (delta == 0)
				continue;

			Include(result, x, y);
			result.mostDelta = delta > result.mostDelta ? delta : result.mostDelta;
			result.totalDelta += delta;
		}
	}

	return result;
}

DiffResult CompareNibblePixels(const Image& expected, const Image& actual)
{
	DiffResult result = {};

	if (expected.width != actual.width || expected.height != actual.height)
		return result;

	result.comparable = true;

	for (uint32_t y = 0; y < expected.height; ++y)
	{
		const uint16_t* expectedRow = reinterpret_cast<const uint16_t*>(expected.bytes + y * expected.pitch);
		const uint16_t* actualRow = reinterpret_cast<const uint16_t*>(actual.bytes + y * actual.pitch);

		for (uint32_t x = 0; x < expected.width; ++x)
		{
			const uint32_t delta = MostNibbleDelta(expectedRow[x], actualRow[x]);
			if (delta == 0)
				continue;

			Include(result, x, y);
			result.mostDelta = delta > result.mostDelta ? delta : result.mostDelta;
			result.totalDelta += delta;
		}
	}

	return result;
}

}
