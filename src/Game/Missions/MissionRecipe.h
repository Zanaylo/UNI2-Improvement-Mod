#pragma once

#include <string>
#include <vector>

class SkillWords;

namespace MissionRecipe
{
	std::string BaseWord(const std::string& word);

	bool UnknownWord(const std::vector<std::string>& recipe, const SkillWords& words, std::string& outWord);
}
