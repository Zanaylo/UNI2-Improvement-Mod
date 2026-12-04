#include "Network/PaletteHub/PaletteHubCredit.h"

#include <algorithm>
#include <cstring>
#include <functional>

namespace {

bool IsOwnName(const std::string& author, const std::vector<std::string>& ownNames)
{
	return std::any_of(ownNames.begin(), ownNames.end(), [&author](const std::string& own)
	{
		return !own.empty() && _stricmp(own.c_str(), author.c_str()) == 0;
	});
}

}

std::vector<std::string> PaletteHubCredit::Suggest(const std::vector<std::string>& fileAuthors,
	const std::vector<std::string>& ownNames)
{
	std::vector<std::string> suggestions;
	suggestions.reserve(fileAuthors.size());

	for (const std::string& author : fileAuthors)
		suggestions.push_back(IsOwnName(author, ownNames) ? std::string() : author);

	return suggestions;
}

bool PaletteHubCredit::Agree(const std::vector<std::string>& suggestions)
{
	return std::adjacent_find(suggestions.begin(), suggestions.end(), std::not_equal_to<>()) == suggestions.end();
}

std::vector<std::string> PaletteHubCredit::Resolve(const std::string& typed, const std::vector<std::string>& suggestions,
	bool typedForAll)
{
	if (typedForAll || !typed.empty())
		return std::vector<std::string>(suggestions.size(), typed);

	return suggestions;
}
