#pragma once

#include <cstdint>
#include <vector>

namespace Stage3D
{
	struct IndexSpan
	{
		uint32_t first = 0;
		uint32_t count = 0;
	};

	IndexSpan RebaseToSpan(std::vector<uint32_t>& indices);
	bool IndexRunFits(uint32_t startIndex, uint32_t indexCount, uint32_t indexBytes, uint32_t bufferBytes);
}
