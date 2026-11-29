#pragma once

#include <string>
#include <vector>

namespace VoiceBatch
{
	struct Pair
	{
		int line = -1;
		std::string file;
	};

	struct Plan
	{
		std::vector<Pair> pairs;
		int unusedFiles = 0;
		int untouchedLines = 0;
	};

	Plan Match(const std::vector<std::string>& lineStems, const std::vector<std::string>& files);

	bool NaturalLess(const std::string& left, const std::string& right);
}
