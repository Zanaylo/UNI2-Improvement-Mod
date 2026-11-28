#pragma once

#include <map>
#include <string>
#include <vector>

struct ModOption
{
	enum class Kind
	{
		Choice,
		Toggle,
	};

	std::string key;
	std::string label;
	std::string description;
	Kind kind = Kind::Choice;
	std::vector<std::string> choices;
	std::string fallback;
};

namespace ModOptions
{
	constexpr const char* kFolder = "options";
	constexpr const char* kOn = "on";
	constexpr const char* kOff = "off";

	std::vector<ModOption> Parse(const std::string& text);

	std::string Resolve(const ModOption& option, const std::string& raw);
	bool IsOn(const ModOption& option, const std::string& raw);

	std::vector<std::string> ActiveFolders(const std::vector<ModOption>& options,
		const std::map<std::string, std::string>& chosen);
}
