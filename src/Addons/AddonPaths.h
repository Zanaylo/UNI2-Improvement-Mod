#pragma once

#include <string>

namespace AddonPaths
{
	std::string Resolve(const std::string& folder, const std::string& path);
	bool ResolveContained(const std::string& folder, const std::string& path, std::string& outResolved);
	std::string RmlUrl(const std::string& root, const std::string& fullPath);
	std::string FromRmlUrl(const std::string& root, const std::string& rmlPath);
}
