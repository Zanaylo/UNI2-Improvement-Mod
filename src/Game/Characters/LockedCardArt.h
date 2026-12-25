#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace LockedCardArt
{
	std::string WithLockedNames(const std::string& layout);

	bool WithLockedCards(const std::vector<uint8_t>& pat, std::vector<uint8_t>& out);
}
