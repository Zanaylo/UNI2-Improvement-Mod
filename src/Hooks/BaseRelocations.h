#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace BaseRelocations
{
	bool Parse(const uint8_t* directory, size_t directorySize, uint32_t rangeRva, size_t rangeSize,
		std::vector<size_t>& outOffsets);

	bool InRange(uintptr_t imageBase, size_t imageSize, uintptr_t rangeStart, size_t rangeSize,
		std::vector<size_t>& outOffsets);
}
