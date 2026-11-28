#pragma once

#include <string>
#include <vector>

namespace ThemeFile
{
	struct Entry
	{
		int scene;
		std::string ref;
	};

	struct Loop
	{
		std::string ref;
		double seconds;
	};

	struct Theme
	{
		std::string name;
		std::string author;
		std::string notes;
		std::vector<Entry> map;
		std::vector<Loop> loops;
		std::vector<std::string> themeExtra;
		std::vector<std::string> otherSections;
	};

	Theme Parse(const std::string& text);
	std::string Serialize(const Theme& theme);

	int SceneOf(const Theme& theme, const std::string& ref);
	bool Add(Theme& theme, const std::string& ref, const std::vector<int>& scenes);
	bool Remove(Theme& theme, const std::string& ref);
	bool SetScene(Theme& theme, const std::string& ref, int scene);
	void SetLoop(Theme& theme, const std::string& ref, double seconds);
}
