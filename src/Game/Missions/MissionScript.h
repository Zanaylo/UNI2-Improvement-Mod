#pragma once

#include <string>
#include <utility>
#include <vector>

namespace MissionScript
{
	constexpr int kFirstCategory = 13;

	struct Menu
	{
		std::string title;
		std::string explanation;
	};

	struct Entry
	{
		std::string title;
		std::string explanation;
		std::string stringId;
		std::string position;
		std::string dummy;
		std::string gauge;
		int slot = 0;
		int menu = 0;
		std::vector<std::string> recipe;
		std::vector<std::pair<std::string, int>> overrides;
	};

	const char* const* OverrideKeys(size_t& outCount);
	bool IsAllowedOverride(const std::string& key);

	bool Compose(const std::string& base, const std::vector<Entry>& entries, const std::vector<Menu>& menus,
		std::string& out);
}
