#include "D3D9/Stage3D/IndexSpan.h"

#include <algorithm>

namespace Stage3D
{

IndexSpan RebaseToSpan(std::vector<uint32_t>& indices)
{
	if (indices.empty())
		return {};

	const auto [lowest, highest] = std::minmax_element(indices.begin(), indices.end());
	const IndexSpan span = { *lowest, *highest - *lowest + 1 };

	for (uint32_t& index : indices)
		index -= span.first;

	return span;
}

bool IndexRunFits(uint32_t startIndex, uint32_t indexCount, uint32_t indexBytes, uint32_t bufferBytes)
{
	if (indexCount == 0)
		return false;

	const uint64_t end = (static_cast<uint64_t>(startIndex) + indexCount) * indexBytes;
	return end <= bufferBytes;
}

}
