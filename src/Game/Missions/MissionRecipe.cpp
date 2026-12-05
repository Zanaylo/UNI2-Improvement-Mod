#include "Game/Missions/MissionRecipe.h"

#include "Game/Missions/SkillWords.h"

#include <cstring>

namespace {

struct Prefix
{
	const char* text;
	const char* exceptions[3];
};

// The order and the exceptions are getSkillEff's in grpdat/tutorial/_define.txt.
constexpr Prefix kLeadingPrefixes[] = {
	{ "d", {} },
	{ "l", { "lin" } },
	{ "i", {} },
	{ "h", {} },
	{ ">", {} },
	{ "*", {} },
	{ "_", {} },
	{ "=", {} },
	{ "f", {} },
	{ "c", { "car", "cha", "checkpoint" } },
	{ "r", {} },
};

constexpr const char* kTrailingPairs[][2] = { { "(", ")" }, { "[", "]" }, { "{", "}" } };
constexpr const char* kReleasePrefixes[] = { "#A#", "#B#", "#C#" };
constexpr const char* kStatePrefix = ":";

bool StartsWith(const std::string& word, const char* prefix)
{
	return word.compare(0, strlen(prefix), prefix) == 0;
}

bool Excepted(const std::string& word, const Prefix& prefix)
{
	for (const char* exception : prefix.exceptions)
	{
		if (exception != nullptr && StartsWith(word, exception))
			return true;
	}

	return false;
}

void StripWhiff(std::string& word)
{
	if (word.size() >= 2 && word.front() == '(' && word.back() == ')')
		word = word.substr(1, word.size() - 2);
}

void StripLeading(std::string& word)
{
	for (const Prefix& prefix : kLeadingPrefixes)
	{
		if (StartsWith(word, prefix.text) && !Excepted(word, prefix))
			word.erase(0, strlen(prefix.text));
	}
}

void StripTrailing(std::string& word)
{
	for (const auto& pair : kTrailingPairs)
	{
		const size_t open = word.find(pair[0]);
		const size_t close = word.find(pair[1]);

		if (open != std::string::npos && close != std::string::npos && open > 0 && open < close)
			word.erase(open);
	}
}

void StripRelease(std::string& word)
{
	for (const char* prefix : kReleasePrefixes)
	{
		if (StartsWith(word, prefix))
			word.erase(0, strlen(prefix));
	}

	if (StartsWith(word, kStatePrefix))
		word.erase(0, strlen(kStatePrefix));
}

}

std::string MissionRecipe::BaseWord(const std::string& word)
{
	std::string base = word;

	StripWhiff(base);
	StripLeading(base);
	StripTrailing(base);
	StripRelease(base);

	return base;
}

bool MissionRecipe::UnknownWord(const std::vector<std::string>& recipe, const SkillWords& words, std::string& outWord)
{
	outWord.clear();

	for (const std::string& step : recipe)
	{
		if (words.Has(BaseWord(step)))
			continue;

		outWord = step;
		return true;
	}

	return false;
}
