#pragma once

#include <string>

namespace StagedAssets
{
	struct Outcome
	{
		int installed = 0;
		int failed = 0;
	};

	Outcome Install(const std::string& gameFolder);
}
