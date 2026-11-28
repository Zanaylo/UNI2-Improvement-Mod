#pragma once

#include "Core/Formats/DdsImage.h"

#include <cstdint>
#include <vector>

namespace ImageDecode
{
	using Image = DdsImage::Image;

	bool Decode(const std::vector<uint8_t>& blob, Image& out);
	bool DecodeFitted(const std::vector<uint8_t>& blob, int maxSide, Image& out);
}
