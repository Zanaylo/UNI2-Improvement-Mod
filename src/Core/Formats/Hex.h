#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Hex
{
	std::string Encode(const std::vector<uint8_t>& bytes);
}
