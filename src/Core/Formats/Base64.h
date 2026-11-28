#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Base64
{
	std::string Encode(const std::vector<uint8_t>& data);
	bool Decode(const std::string& text, std::vector<uint8_t>& out);
}
