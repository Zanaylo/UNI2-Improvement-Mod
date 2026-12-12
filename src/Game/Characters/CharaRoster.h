#pragma once

#include "Game/Characters/RosterDeclarations.h"

#include <string>
#include <vector>

class FileIndex;

namespace CharaRoster
{
	struct PackCharacters
	{
		std::vector<int> added;
		std::vector<RosterDeclarations::Refused> refused;
	};

	void Layer(FileIndex& into);

	bool Report(const std::string& packPath, PackCharacters& out);

	std::string Name(int number);

	std::string PackName(int packIndex);
}
