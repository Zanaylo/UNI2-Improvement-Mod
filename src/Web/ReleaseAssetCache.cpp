#include "Web/ReleaseAssetCache.h"

#include "Core/FileSystem.h"

#include <Windows.h>
#include <ShlObj.h>

#include <cctype>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace {

constexpr const char* kExtension = ".cache";

std::string Slug(const std::string& text)
{
	std::string out;

	for (const char raw : text)
	{
		const unsigned char c = static_cast<unsigned char>(raw);
		out.push_back(isalnum(c) ? static_cast<char>(tolower(c)) : '_');
	}

	return out;
}

std::string PrefixOf(const std::string& owner, const std::string& repo, const std::string& assetName)
{
	return Slug(owner) + "-" + Slug(repo) + "-" + Slug(assetName) + "-";
}

bool ReadCached(const std::string& path, std::string& out)
{
	std::vector<uint8_t> bytes;

	if (!ReadWholeFile(path, bytes))
		return false;

	out.assign(bytes.begin(), bytes.end());
	return true;
}

void DropOlderCopies(const std::string& folder, const std::string& prefix, const std::string& keep)
{
	for (const std::string& file : ListFileNames(folder))
	{
		if (file.compare(0, prefix.size(), prefix) == 0 && file != keep)
			DeleteFileA((folder + "\\" + file).c_str());
	}
}

void Store(const std::string& folder, const std::string& prefix, const std::string& file, const std::string& text)
{
	SHCreateDirectoryExA(nullptr, folder.c_str(), nullptr);

	if (WriteWholeFile(folder + "\\" + file, std::vector<uint8_t>(text.begin(), text.end())))
		DropOlderCopies(folder, prefix, file);
}

}

bool ReleaseAssetCache::Text(const std::string& folder, const std::string& owner, const std::string& repo,
	const GitHubRelease::Asset& asset, const Fetch& fetch, std::string& outText)
{
	outText.clear();

	const bool cacheable = !folder.empty() && asset.id != 0;
	const std::string prefix = PrefixOf(owner, repo, asset.name);
	const std::string file = prefix + std::to_string(asset.id) + kExtension;

	if (cacheable && ReadCached(folder + "\\" + file, outText))
		return true;

	if (!fetch(asset.url, outText))
		return false;

	if (cacheable)
		Store(folder, prefix, file, outText);

	return true;
}
