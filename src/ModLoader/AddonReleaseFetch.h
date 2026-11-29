#pragma once

#include "ModLoader/AddonCatalog.h"
#include "Web/GitHubRelease.h"

#include <string>

namespace AddonReleaseFetch
{
	constexpr const char* kCacheFolder = "Cache\\Addons";

	bool AssetText(const std::string& cacheFolder, const std::string& repoUrl, const GitHubRelease::Asset& asset,
		std::string& outText);

	bool Manifest(const std::string& cacheFolder, const std::string& repoUrl, AddonCatalog::ReleaseManifest& outManifest,
		std::string& outError);
}
