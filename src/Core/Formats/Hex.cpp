#include "Core/Formats/Hex.h"

namespace {

constexpr const char* kDigits = "0123456789abcdef";

}

std::string Hex::Encode(const std::vector<uint8_t>& bytes)
{
	std::string out;
	out.reserve(bytes.size() * 2);

	for (const uint8_t byte : bytes)
	{
		out.push_back(kDigits[byte >> 4]);
		out.push_back(kDigits[byte & 0x0f]);
	}

	return out;
}
