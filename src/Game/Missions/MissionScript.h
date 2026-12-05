#pragma once

#include <string>
#include <vector>

namespace MissionScript
{
	constexpr int kCategory = 13;

	struct Entry
	{
		std::string title;
		std::string explanation;
		std::string stringId;
		std::string position;
		std::string dummy;
		std::string gauge;
		int slot = 0;
		std::vector<std::string> recipe;
	};

	bool Compose(const std::string& base, const std::vector<Entry>& entries, const std::string& menuTitle,
		const std::string& menuExplanation, std::string& out);
}
