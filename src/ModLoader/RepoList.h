#pragma once

#include <string>
#include <vector>

namespace RepoList
{
	constexpr const char* kFileName = "repo.txt";

	enum class Kind
	{
		GitHubRepo,
		DirectUrl
	};

	struct Entry
	{
		Kind kind = Kind::GitHubRepo;
		std::string url;
		std::string owner;
		std::string repo;
		std::string raw;
	};

	std::string FilePathIn(const std::string& dir);
	std::vector<Entry> Parse(const std::string& text);
	std::vector<Entry> LoadFile(const std::string& filePath);
	std::vector<Entry> LoadFromDirectories(const std::vector<std::string>& dirs);
	bool HasEntriesIn(const std::string& dir);

	std::string SyncIniPath(const std::string& modRootDir);
	bool IsRecordedPackInstalled(const std::string& modRootDir, const std::string& modsDir, const std::string& url);
	void RecordInstalledPack(const std::string& modRootDir, const std::string& url, const std::string& fileName);
}
