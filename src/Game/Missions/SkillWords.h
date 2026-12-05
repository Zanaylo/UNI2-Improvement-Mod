#pragma once

#include <string>
#include <unordered_set>

class SkillWords
{
public:
	int Load(const std::string& defineText);

	bool Has(const std::string& word) const;
	int Count() const;

private:
	std::unordered_set<std::string> m_words;
};
