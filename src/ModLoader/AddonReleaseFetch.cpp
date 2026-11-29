#include "ModLoader/AddonReleaseFetch.h"

#include "Web/Http.h"
#include "Web/ReleaseAssetCache.h"

namespace {

constexpr const char* kAddonReleaseManifestName = "addon-manifest.json";
constexpr const char* kFallbackManifestName = "manifest.json";

bool Download(const std::string& url, std::string& outText)
{
	std::string error;
	return Http::GetText(url, outText, error);
}

}

bool AddonReleaseFetch::AssetText(const std::string& cacheFolder, const std::string& repoUrl,
	const GitHubRelease::Asset& asset, std::string& outText)
{
	outText.clear();

	std::string owner;
	std::string repo;

	if (!AddonCatalog::IsTrustedGitHubUrl(asset.url) || !AddonCatalog::ParseGitHubRepo(repoUrl, owner, repo))
		return false;

	return ReleaseAssetCache::Text(cacheFolder, owner, repo, asset, Download, outText);
}

bool AddonReleaseFetch::Manifest(const std::string& cacheFolder, const std::string& repoUrl,
	AddonCatalog::ReleaseManifest& outManifest, std::string& outError)
{
	outManifest = AddonCatalog::ReleaseManifest();
	outError.clear();

	std::string owner;
	std::string repo;

	if (!AddonCatalog::IsHttpsUrl(repoUrl) || !AddonCatalog::ParseGitHubRepo(repoUrl, owner, repo))
	{
		outError = "Invalid HTTPS GitHub URL: " + repoUrl;
		return false;
	}

	const std::string releaseApi = "https://api.github.com/repos/" + owner + "/" + repo + "/releases/latest";
	std::string releaseJson;

	if (!Http::GetText(releaseApi, releaseJson, outError))
		return false;

	GitHubRelease::Release release;

	if (!GitHubRelease::ParseLatest(releaseJson, release, outError))
		return false;

	const GitHubRelease::Asset* manifestAsset = release.FindAsset(kAddonReleaseManifestName);

	if (manifestAsset == nullptr)
		manifestAsset = release.FindAsset(kFallbackManifestName);

	std::string manifestJson;

	if (manifestAsset != nullptr)
		AssetText(cacheFolder, repoUrl, *manifestAsset, manifestJson);

	if (!AddonCatalog::ResolveRelease(release, manifestJson, repoUrl, outManifest))
	{
		outError = repo + " release " + release.tag + " has no downloadable .zip asset.";
		return false;
	}

	if (outManifest.name.empty())
		outManifest.name = repo;

	if (outManifest.folder.empty())
		outManifest.folder = repo;

	return true;
}
