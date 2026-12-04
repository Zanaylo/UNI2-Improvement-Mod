#pragma once

#include <string>
#include <vector>

namespace PaletteHubCredit
{
	std::vector<std::string> Suggest(const std::vector<std::string>& fileAuthors, const std::vector<std::string>& ownNames);
	bool Agree(const std::vector<std::string>& suggestions);
	std::vector<std::string> Resolve(const std::string& typed, const std::vector<std::string>& suggestions, bool typedForAll);
}
