#pragma once

#include "Game/Characters/RosterDeclarations.h"

#include <string>
#include <vector>

namespace RosterText
{
	using Characters = std::vector<RosterDeclarations::Character>;

	std::vector<int> DefinedNumbers(const std::string& charaTable);

	std::vector<std::vector<int>> SelectRows(const std::string& charaTable);

	std::string ComposeCharaTable(const std::string& base, const Characters& added);

	std::string ComposeSelectIcons(const std::string& base, const std::string& composedCharaTable,
		const Characters& added);

	std::string ComposeNames(const std::string& base, const Characters& added);
}
