#include "ModLoader/RepoList.h"

#include "Core/FileSystem.h"
#include "Core/Text/TextList.h"
#include "ModLoader/AddonCatalog.h"

#include <Windows.h>

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kByteOrderMark = "\xEF\xBB\xBF";
constexpr const char* kSyncSection = "Packs";

std::string Trim(const std::string& text)
{
	const size_t first = text.find_first_not_of(" \t\r\n");

	if (first == std::string::npos)
		return std::string();

	const size_t last = text.find_last_not_of(" \t\r\n");
	return text.substr(first, last - first + 1);
}

std::string EnsureSlash(const std::string& dir)
{
	if (dir.empty() || dir.back() == '\\' || dir.back() == '/')
		return dir;

	return dir + "\\";
}

std::string StripInlineComment(const std::string& line)
{
	for (size_t i = 1; i < line.size(); ++i)
	{
		if ((line[i] == '#' || line[i] == ';') && isspace(static_cast<unsigned char>(line[i - 1])))
			return Trim(line.substr(0, i));
	}

	return line;
}

bool IsDirectGitHubFileUrl(const std::string& url)
{
	return url.find("/releases/download/") != std::string::npos ||
		url.find("/archive/") != std::string::npos ||
		(url.size() > 4 && _stricmp(url.c_str() + url.size() - 4, ".zip") == 0);
}

bool IsGoogleDriveUrl(const std::string& url)
{
	return url.find("drive.google.com") != std::string::npos ||
		url.find("drive.usercontent.google.com") != std::string::npos;
}

bool IsValidGitHubSegment(const std::string& seg)
{
	if (seg.empty())
		return false;

	for (char c : seg)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (!isalnum(uc) && c != '-' && c != '_' && c != '.')
			return false;
	}

	return seg != "." && seg != "..";
}

bool ParseGitHubShorthand(const std::string& line, std::string& outOwner, std::string& outRepo)
{
	if (line.find("://") != std::string::npos || line.find(' ') != std::string::npos ||
		line.find('\t') != std::string::npos)
	{
		return false;
	}

	const size_t slash = line.find('/');

	if (slash == std::string::npos || slash == 0 || line.find('/', slash + 1) != std::string::npos)
		return false;

	std::string owner = line.substr(0, slash);
	std::string repo = line.substr(slash + 1);

	if (repo.size() > 4 && _stricmp(repo.c_str() + repo.size() - 4, ".git") == 0)
		repo.erase(repo.size() - 4);

	if (!IsValidGitHubSegment(owner) || !IsValidGitHubSegment(repo))
		return false;

	outOwner = std::move(owner);
	outRepo = std::move(repo);
	return true;
}

bool ContainsEntry(const std::vector<RepoList::Entry>& entries, const RepoList::Entry& candidate)
{
	for (const RepoList::Entry& existing : entries)
	{
		if (candidate.kind == RepoList::Kind::GitHubRepo && existing.kind == RepoList::Kind::GitHubRepo)
		{
			if (TextList::SameNoCase(existing.owner, candidate.owner) &&
				TextList::SameNoCase(existing.repo, candidate.repo))
			{
				return true;
			}
			continue;
		}

		if (TextList::SameNoCase(existing.url, candidate.url))
			return true;
	}

	return false;
}

std::string NormalizeKey(const std::string& url)
{
	std::string owner;
	std::string repo;

	if (AddonCatalog::ParseGitHubRepo(url, owner, repo) && !IsDirectGitHubFileUrl(url))
	{
		std::string key = "gh:" + owner + "/" + repo;
		for (char& c : key)
			c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		return key;
	}

	uint64_t hash = 14695981039346656037ull;
	for (char c : url)
	{
		hash ^= static_cast<unsigned char>(tolower(static_cast<unsigned char>(c)));
		hash *= 1099511628211ull;
	}

	char buf[32] = {};
	sprintf_s(buf, "url:%016llx", static_cast<unsigned long long>(hash));
	return buf;
}

void EnsureParentFolder(const std::string& filePath)
{
	const size_t slash = filePath.find_last_of("\\/");
	if (slash == std::string::npos)
		return;

	const std::string folder = filePath.substr(0, slash);
	for (size_t at = folder.find('\\', 3); at != std::string::npos; at = folder.find('\\', at + 1))
		CreateDirectoryA(folder.substr(0, at).c_str(), nullptr);

	CreateDirectoryA(folder.c_str(), nullptr);
}

bool PathExists(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

}

std::string RepoList::FilePathIn(const std::string& dir)
{
	if (dir.empty())
		return std::string();

	return EnsureSlash(dir) + kFileName;
}

std::vector<RepoList::Entry> RepoList::Parse(const std::string& text)
{
	std::vector<Entry> out;
	const std::string clean = text.compare(0, 3, kByteOrderMark) == 0 ? text.substr(3) : text;

	size_t cursor = 0;

	while (cursor < clean.size())
	{
		const size_t end = clean.find('\n', cursor);
		std::string line = Trim(end == std::string::npos ? clean.substr(cursor) : clean.substr(cursor, end - cursor));
		cursor = end == std::string::npos ? clean.size() : end + 1;

		if (line.empty() || line[0] == '#' || line[0] == ';')
			continue;

		line = StripInlineComment(line);

		if (line.empty())
			continue;

		Entry entry;
		entry.raw = line;

		const bool isHttps = AddonCatalog::IsHttpsUrl(line);
		const bool isHttp = line.size() >= 10 && _strnicmp(line.c_str(), "http://", 7) == 0;

		if (isHttps || isHttp)
		{
			std::string owner;
			std::string repo;

			if (!IsGoogleDriveUrl(line) && !IsDirectGitHubFileUrl(line) &&
				AddonCatalog::ParseGitHubRepo(line, owner, repo))
			{
				entry.kind = Kind::GitHubRepo;
				entry.owner = std::move(owner);
				entry.repo = std::move(repo);
				entry.url = "https://github.com/" + entry.owner + "/" + entry.repo;
			}
			else
			{
				entry.kind = Kind::DirectUrl;
				entry.url = line;
			}
		}
		else if (ParseGitHubShorthand(line, entry.owner, entry.repo))
		{
			entry.kind = Kind::GitHubRepo;
			entry.url = "https://github.com/" + entry.owner + "/" + entry.repo;
		}
		else
		{
			continue;
		}

		if (!ContainsEntry(out, entry))
			out.push_back(std::move(entry));
	}

	return out;
}

std::vector<RepoList::Entry> RepoList::LoadFile(const std::string& filePath)
{
	if (filePath.empty())
		return {};

	std::vector<uint8_t> bytes;

	if (!ReadWholeFile(filePath, bytes) || bytes.empty())
		return {};

	return Parse(std::string(bytes.begin(), bytes.end()));
}

std::vector<RepoList::Entry> RepoList::LoadFromDirectories(const std::vector<std::string>& dirs)
{
	std::vector<Entry> combined;

	for (const std::string& dir : dirs)
	{
		if (dir.empty())
			continue;

		for (Entry& entry : LoadFile(FilePathIn(dir)))
		{
			if (!ContainsEntry(combined, entry))
				combined.push_back(std::move(entry));
		}
	}

	return combined;
}

bool RepoList::HasEntriesIn(const std::string& dir)
{
	return !LoadFile(FilePathIn(dir)).empty();
}

std::string RepoList::SyncIniPath(const std::string& modRootDir)
{
	return EnsureSlash(modRootDir) + "Config\\RepoSync.ini";
}

bool RepoList::IsRecordedPackInstalled(const std::string& modRootDir, const std::string& modsDir,
	const std::string& url)
{
	if (modRootDir.empty() || modsDir.empty() || url.empty())
		return false;

	char fileName[MAX_PATH] = {};
	const std::string ini = SyncIniPath(modRootDir);
	const std::string key = NormalizeKey(url);
	GetPrivateProfileStringA(kSyncSection, key.c_str(), "", fileName, sizeof(fileName), ini.c_str());

	if (fileName[0] == '\0')
		return false;

	return PathExists(EnsureSlash(modsDir) + fileName) ||
		PathExists(EnsureSlash(modRootDir) + "Packs\\" + fileName);
}

void RepoList::RecordInstalledPack(const std::string& modRootDir, const std::string& url,
	const std::string& fileName)
{
	if (modRootDir.empty() || url.empty() || fileName.empty())
		return;

	const std::string ini = SyncIniPath(modRootDir);
	EnsureParentFolder(ini);
	const std::string key = NormalizeKey(url);
	WritePrivateProfileStringA(kSyncSection, key.c_str(), fileName.c_str(), ini.c_str());
}
