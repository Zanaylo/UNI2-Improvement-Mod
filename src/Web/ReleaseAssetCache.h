#pragma once

#include "Web/GitHubRelease.h"

#include <functional>
#include <string>

namespace ReleaseAssetCache
{
	using Fetch = std::function<bool(const std::string& url, std::string& outText)>;

	bool Text(const std::string& folder, const std::string& owner, const std::string& repo,
		const GitHubRelease::Asset& asset, const Fetch& fetch, std::string& outText);
}
