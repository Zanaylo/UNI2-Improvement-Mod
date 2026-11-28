#pragma once

#include <string>
#include <vector>

namespace CoverPaths
{
	enum class Kind
	{
		Tag,
		Soundpack,
	};

	bool IsImage(const std::string& path);

	std::vector<std::string> Candidates(Kind kind, const std::string& name, const std::string& modRoot);
	std::string Target(Kind kind, const std::string& name, const std::string& modRoot, const std::string& image);
}
