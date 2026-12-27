#pragma once

#include <map>
#include <string>
#include <vector>

namespace SoundSituations
{
	struct Uses
	{
		std::vector<std::string> names;
		bool matchup = false;
	};

	using Table = std::map<int, Uses>;

	Table Parse(const std::string& text);
	Uses Of(const Table& table, int slot);
}
