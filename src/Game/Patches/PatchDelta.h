#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace PatchDelta
{
	constexpr const char* kSuffix = ".delta";

	bool IsDelta(const std::string& path);

	bool BaseOf(const std::vector<uint8_t>& delta, std::string& folder, std::string& file);

	bool Apply(const std::vector<uint8_t>& delta, const std::vector<uint8_t>& base, std::vector<uint8_t>& out);
}
