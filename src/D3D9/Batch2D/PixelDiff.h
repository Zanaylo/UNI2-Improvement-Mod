#pragma once

#include <cstdint>

namespace Batch2D
{
	struct Image
	{
		const uint8_t* bytes;
		uint32_t width;
		uint32_t height;
		uint32_t pitch;
	};

	struct DiffResult
	{
		bool comparable;
		uint32_t differing;
		uint32_t mostDelta;
		uint64_t totalDelta;
		uint32_t left;
		uint32_t top;
		uint32_t right;
		uint32_t bottom;
	};

	DiffResult ComparePixels(const Image& expected, const Image& actual, bool withAlpha);
	DiffResult CompareNibblePixels(const Image& expected, const Image& actual);
}
