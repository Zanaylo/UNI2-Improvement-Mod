#include "Addons/AddonUpdateCheck.h"

#include "Addons/AddonManager.h"
#include "Addons/AddonManifest.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/FileSystem.h"
#include "Core/Formats/Json.h"
#include "Core/Formats/ZipArchive.h"
#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Core/Text/TextList.h"
#include "Core/logger.h"
#include "Game/Engine/GameState.h"
#include "Game/Files/ModPacks.h"
#include "Core/utils.h"
#include "ModLoader/AddonCatalog.h"
#include "ModLoader/AddonReleaseFetch.h"
#include "ModLoader/RepoList.h"
#include "Overlay/Hud/NotificationBar.h"
#include "Overlay/Hud/Toast.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Web/GitHubRelease.h"
#include "Web/Http.h"

#include <Windows.h>
#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kManifestName = "addon.ini";
constexpr const char* kSourceFile = ".addon-source.json";
constexpr const char* kCatalogAssetName = "addons-manifest.json";
constexpr const char* kOfficialRepoUrl = "https://github.com/Zanaylo/UNI2-Improvement-Mod";
constexpr uint64_t kLargeArchiveWarnBytes = 500ull * 1024ull * 1024ull;

struct SourceMeta
{
	std::string url;
	std::string tag;
	std::string version;
	std::string sha256;
	std::string source;
	std::string id;
};

struct InstalledSnapshot
{
	std::string id;
	std::string name;
	std::string folder;
	std::string folderName;
	std::string githubUrl;
	std::string version;
	std::string tag;
	std::string sha256;
	bool isLuaOnly = false;
	bool hasModules = false;
};

struct AvailableUpdate
{
	std::string id;
	std::string name;
	std::string folder;
	std::string folderName;
	std::string currentVersion;
	std::string latestVersion;
	std::string latestTag;
	std::string downloadUrl;
	std::string sha256;
	std::string repoUrl;
	std::string releasePage;
	std::string sourceKind;
	bool isLuaOnly = false;
	bool hasModules = false;
	bool updating = false;
	bool updated = false;
	bool failed = false;
	bool requiresRestart = false;
	std::string status;
};

struct PendingConfirm
{
	bool isRepoInstall = false;
	bool isFileMod = false;
	int updateIndex = -1;
	std::string label;
	std::string tempZip;
	std::string actualSha;
	std::string targetFolder;
	std::string packFileName;
	SourceMeta meta;
	std::vector<std::string> warnings;
};

struct QueuedToast
{
	ToastKind kind = ToastKind::Info;
	std::string title;
	std::string text;
	std::string barText;
};

std::mutex g_lock;
std::vector<AvailableUpdate> g_updates;
std::deque<PendingConfirm> g_confirmQueue;
std::deque<QueuedToast> g_toastQueue;
std::vector<std::string> g_repoAttempted;
std::string g_statusText = "Not checked yet.";

std::atomic<bool> g_checking{ false };
std::atomic<bool> g_updating{ false };
std::atomic<AddonUpdateCheck::InstallState> g_installState{ AddonUpdateCheck::InstallState::Idle };
std::atomic<bool> g_popupOpen{ false };
std::atomic<bool> g_pendingAnnounce{ false };
std::atomic<bool> g_pendingLuaReload{ false };
std::atomic<bool> g_pendingModsRescan{ false };

std::string LeafOf(const std::string& path)
{
	std::string clean = path;
	while (!clean.empty() && (clean.back() == '\\' || clean.back() == '/'))
		clean.pop_back();

	const size_t slash = clean.find_last_of("\\/");
	return slash == std::string::npos ? clean : clean.substr(slash + 1);
}

std::string AddonCacheFolder()
{
	return GetModRootPath(AddonReleaseFetch::kCacheFolder);
}

std::string GameModsRoot()
{
	std::string dir = GetModDirectory();
	while (!dir.empty() && (dir.back() == '\\' || dir.back() == '/'))
		dir.pop_back();
	return dir + "\\mods";
}

std::string StemOf(const std::string& path)
{
	const std::string leaf = LeafOf(path);
	const size_t dot = leaf.rfind('.');
	return dot == std::string::npos ? leaf : leaf.substr(0, dot);
}

bool IsReservedFileName(const std::string& name)
{
	const size_t dot = name.find('.');
	std::string stem = dot == std::string::npos ? name : name.substr(0, dot);

	while (!stem.empty() && stem.back() == ' ')
		stem.pop_back();

	static const char* const kReserved[] = {
		"CON", "PRN", "AUX", "NUL",
		"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
		"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
	};

	for (const char* reserved : kReserved)
	{
		if (_stricmp(stem.c_str(), reserved) == 0)
			return true;
	}

	return false;
}

std::string CleanFileSegment(const std::string& raw)
{
	std::string out;

	for (char c : raw)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (isalnum(uc) || c == '-' || c == '_' || c == '.' || c == ' ')
			out.push_back(c);
	}

	while (!out.empty() && (out.front() == ' ' || out.front() == '.'))
		out.erase(out.begin());
	while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
		out.pop_back();

	if (out.size() > 64)
	{
		out.resize(64);
		while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
			out.pop_back();
	}

	if (out.empty() || out == "." || out == ".." || IsReservedFileName(out))
		return std::string();

	return out;
}

std::string SanitizeFileName(const std::string& raw, const std::string& fallback)
{
	const std::string primary = CleanFileSegment(raw);
	if (!primary.empty())
		return primary;

	const std::string secondary = CleanFileSegment(fallback);
	return secondary.empty() ? std::string("addon") : secondary;
}

bool ZipHasAddonManifest(const std::vector<std::string>& names)
{
	for (const std::string& name : names)
	{
		if (TextList::SameNoCase(LeafOf(name), kManifestName))
			return true;
	}

	return false;
}

bool IsValidDriveToken(const std::string& token)
{
	if (token.empty() || token.size() > 128)
		return false;

	for (const char c : token)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (!isalnum(uc) && c != '_' && c != '-')
			return false;
	}

	return true;
}

bool ParseGoogleDriveId(const std::string& url, std::string& outId)
{
	outId.clear();

	if (!AddonCatalog::IsHttpsUrl(url))
		return false;

	const std::string host = Http::HostOf(url);

	if (!TextList::SameNoCase(host, "drive.google.com") &&
		!TextList::SameNoCase(host, "drive.usercontent.google.com"))
	{
		return false;
	}

	const size_t fileD = url.find("/file/d/");
	if (fileD != std::string::npos)
	{
		const size_t start = fileD + 8;
		const size_t end = url.find_first_of("/?#&", start);
		outId = end == std::string::npos ? url.substr(start) : url.substr(start, end - start);
		return IsValidDriveToken(outId);
	}

	const size_t idParam = url.find("id=");
	if (idParam != std::string::npos)
	{
		const size_t start = idParam + 3;
		const size_t end = url.find_first_of("&#/?", start);
		outId = end == std::string::npos ? url.substr(start) : url.substr(start, end - start);
		return IsValidDriveToken(outId);
	}

	return false;
}

std::string ExtractHtmlInputValue(const std::string& html, const char* name)
{
	const std::string needle = std::string("name=\"") + name + "\"";
	const size_t at = html.find(needle);
	if (at == std::string::npos)
		return std::string();

	const size_t val = html.find("value=\"", at);
	if (val == std::string::npos || val - at > 160)
		return std::string();

	const size_t start = val + 7;
	const size_t end = html.find('"', start);
	return end == std::string::npos ? std::string() : html.substr(start, end - start);
}

bool FileExists(const std::string& path)
{
	const DWORD attr = GetFileAttributesA(path.c_str());
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

uint64_t FileSizeBytes(const std::string& path)
{
	WIN32_FILE_ATTRIBUTE_DATA data = {};
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data))
		return 0;

	return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | static_cast<uint64_t>(data.nFileSizeLow);
}

bool IsZipFile(const std::string& path)
{
	const HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

	if (file == INVALID_HANDLE_VALUE)
		return false;

	uint8_t magic[4] = {};
	DWORD read = 0;
	const bool ok = ReadFile(file, magic, sizeof(magic), &read, nullptr) != FALSE && read == 4 &&
		magic[0] == 'P' && magic[1] == 'K';
	CloseHandle(file);
	return ok;
}

void DeleteTree(const std::string& folder)
{
	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA((folder + "\\*").c_str(), &found);

	if (search != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
				continue;

			const std::string child = folder + "\\" + found.cFileName;
			if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			{
				if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
					RemoveDirectoryA(child.c_str());
				else
					DeleteTree(child);
			}
			else
			{
				SetFileAttributesA(child.c_str(), FILE_ATTRIBUTE_NORMAL);
				DeleteFileA(child.c_str());
			}
		}
		while (FindNextFileA(search, &found) != 0);

		FindClose(search);
	}

	RemoveDirectoryA(folder.c_str());
}

bool CheckNoReparsePoints(const std::string& dir, std::string& outError)
{
	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA((dir + "\\*").c_str(), &found);

	if (search == INVALID_HANDLE_VALUE)
		return true;

	bool ok = true;

	do
	{
		if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
			continue;

		if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		{
			outError = "Symlinks/reparse points are not allowed.";
			ok = false;
			break;
		}

		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
		{
			if (!CheckNoReparsePoints(dir + "\\" + found.cFileName, outError))
			{
				ok = false;
				break;
			}
		}
	}
	while (FindNextFileA(search, &found) != 0);

	FindClose(search);
	return ok;
}

void ReadSourceMeta(const std::string& folder, SourceMeta& out)
{
	out = SourceMeta();
	std::vector<uint8_t> bytes;

	if (!ReadWholeFile(folder + "\\" + kSourceFile, bytes))
		return;

	Json::Value root;
	if (!Json::Parse(std::string(bytes.begin(), bytes.end()), root) || !root.IsObject())
		return;

	out.url = root.MemberString("url");
	out.tag = root.MemberString("tag");
	out.version = root.MemberString("version");
	out.sha256 = root.MemberString("sha256");
	out.source = root.MemberString("source");
	out.id = root.MemberString("id");
}

std::string JsonEscape(const std::string& value)
{
	std::string out;
	for (char c : value)
	{
		if (c == '"' || c == '\\')
			out.push_back('\\');
		out.push_back(c);
	}
	return out;
}

void WriteSourceMeta(const std::string& folder, const SourceMeta& meta)
{
	const std::string path = folder + "\\" + kSourceFile;
	const std::string body =
		"{\"url\":\"" + JsonEscape(meta.url) +
		"\",\"tag\":\"" + JsonEscape(meta.tag) +
		"\",\"version\":\"" + JsonEscape(meta.version) +
		"\",\"sha256\":\"" + JsonEscape(meta.sha256) +
		"\",\"source\":\"" + JsonEscape(meta.source) +
		"\",\"id\":\"" + JsonEscape(meta.id) + "\"}\n";
	const std::vector<uint8_t> bytes(body.begin(), body.end());
	WriteWholeFile(path, bytes);
}

std::string ReleasePageUrl(const std::string& repoUrl, const std::string& tag)
{
	std::string owner;
	std::string repo;
	std::string base = AddonCatalog::ParseGitHubRepo(repoUrl, owner, repo)
		? ("https://github.com/" + owner + "/" + repo)
		: std::string(kOfficialRepoUrl);

	if (tag.empty())
		return base + "/releases/latest";

	for (const char c : tag)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (!isalnum(uc) && c != '.' && c != '_' && c != '-')
			return base + "/releases/latest";
	}

	return base + "/releases/tag/" + tag;
}

std::string FormatByteSize(uint64_t bytes)
{
	char buf[64] = {};
	const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
	if (gb >= 1.0)
	{
		sprintf_s(buf, "%.2f GB", gb);
		return buf;
	}

	const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
	sprintf_s(buf, "%.1f MB", mb);
	return buf;
}

void AppendFileListWarning(const char* prefix, const std::vector<std::string>& files,
	std::vector<std::string>& outWarnings)
{
	if (files.empty())
		return;

	std::string line = prefix;
	const size_t shown = files.size() < 6 ? files.size() : 6;
	for (size_t i = 0; i < shown; ++i)
	{
		if (i > 0)
			line += ", ";
		line += files[i];
	}

	if (files.size() > shown)
		line += " (+" + std::to_string(files.size() - shown) + " more)";

	outWarnings.push_back(std::move(line));
}

void PushToast(ToastKind kind, const std::string& title, const std::string& text,
	const std::string& barText = std::string())
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_toastQueue.push_back({ kind, title, text, barText });
}

std::string SharedZipRoot(const std::vector<std::string>& names)
{
	std::string root;
	for (const std::string& name : names)
	{
		const size_t slash = name.find_first_of("\\/");
		if (slash == std::string::npos || slash == 0)
			return std::string();

		const std::string head = name.substr(0, slash);
		if (root.empty())
			root = head;
		else if (!TextList::SameNoCase(root, head))
			return std::string();
	}
	return root;
}

void FindAddonDirs(const std::string& dir, int depth, std::vector<std::string>& outDirs)
{
	if (FileExists(dir + "\\" + kManifestName))
	{
		outDirs.push_back(dir);
		return;
	}

	if (depth >= 2)
		return;

	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA((dir + "\\*").c_str(), &found);

	if (search == INVALID_HANDLE_VALUE)
		return;

	do
	{
		if (found.cFileName[0] == '.' || (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
			continue;

		FindAddonDirs(dir + "\\" + found.cFileName, depth + 1, outDirs);
	}
	while (FindNextFileA(search, &found) != 0);

	FindClose(search);
}

bool InspectZipForUpdate(const std::string& zipPath, std::vector<std::string>& outNames,
	std::vector<std::string>& outWarnings, std::string& outError, bool expectManifest = true)
{
	outNames.clear();

	if (!IsZipFile(zipPath))
	{
		outError = "Downloaded file is not a valid ZIP archive.";
		return false;
	}

	const uint64_t size = FileSizeBytes(zipPath);
	if (size == 0)
	{
		outError = "Downloaded archive is empty.";
		return false;
	}

	if (size >= kLargeArchiveWarnBytes)
		outWarnings.push_back("Large archive (" + FormatByteSize(size) + ") - extraction may take a while.");

	if (!ZipArchive::List(zipPath, outNames) || outNames.empty())
	{
		outError = "Archive is empty or unreadable.";
		return false;
	}

	bool hasManifest = false;
	std::vector<std::string> execFiles;
	std::vector<std::string> nativeFiles;

	for (const std::string& name : outNames)
	{
		if (name.empty() || name.back() == '/' || name.back() == '\\')
			continue;

		if (!AddonCatalog::IsSafeArchiveEntryPath(name))
		{
			outError = "Unsafe path inside archive (" + name + ").";
			return false;
		}

		if (TextList::SameNoCase(LeafOf(name), kManifestName))
			hasManifest = true;

		if (AddonCatalog::IsBlockedAddonFile(name))
			execFiles.push_back(name);
		else if (AddonCatalog::IsNativeBinaryFile(name))
			nativeFiles.push_back(name);
	}

	if (expectManifest && !hasManifest)
		outWarnings.push_back("Archive does not contain an addon.ini manifest.");

	AppendFileListWarning("Contains executable/script file(s): ", execFiles, outWarnings);
	AppendFileListWarning("Contains native binary file(s): ", nativeFiles, outWarnings);
	return true;
}

bool DownloadGoogleDriveFile(const std::string& fileId, const std::string& destPath, std::string& outError)
{
	const std::string firstUrl = "https://drive.usercontent.google.com/download?id=" + fileId +
		"&export=download&confirm=t";

	if (!Http::Download(firstUrl, destPath, nullptr, outError))
		return false;

	if (IsZipFile(destPath))
		return true;

	std::vector<uint8_t> htmlBytes;
	if (!ReadWholeFile(destPath, htmlBytes) || htmlBytes.empty())
	{
		outError = "Google Drive returned an empty or non-zip response.";
		return false;
	}

	const std::string html(htmlBytes.begin(), htmlBytes.end());
	const std::string confirm = ExtractHtmlInputValue(html, "confirm");
	const std::string uuid = ExtractHtmlInputValue(html, "uuid");

	if (confirm.empty() && uuid.empty())
	{
		outError = "Google Drive did not return a zip archive.";
		return false;
	}

	std::string retryUrl = "https://drive.usercontent.google.com/download?id=" + fileId + "&export=download";
	if (!confirm.empty())
		retryUrl += "&confirm=" + confirm;
	if (!uuid.empty())
		retryUrl += "&uuid=" + uuid;

	DeleteFileA(destPath.c_str());

	if (!Http::Download(retryUrl, destPath, nullptr, outError))
		return false;

	if (!IsZipFile(destPath))
	{
		outError = "Downloaded Google Drive file is not a valid zip archive.";
		return false;
	}

	return true;
}

bool MarkRepoAttempted(const std::string& url)
{
	std::lock_guard<std::mutex> lock(g_lock);
	for (const std::string& seen : g_repoAttempted)
	{
		if (TextList::SameNoCase(seen, url))
			return false;
	}
	g_repoAttempted.push_back(url);
	return true;
}

bool ExtractZipIntoAddonFolder(const std::string& zipPath, const std::string& targetFolder, std::string& outError);

bool FinalizeRepoInstall(const PendingConfirm& item, std::string& outError)
{
	if (item.isFileMod)
	{
		const std::string modsDir = GameModsRoot();
		CreateDirectoryTree(modsDir);

		std::string fileName = SanitizeFileName(item.packFileName, "mod");
		if (fileName.size() < 4 || _stricmp(fileName.c_str() + fileName.size() - 4, ".zip") != 0)
			fileName += ".zip";

		const std::string destZip = modsDir + "\\" + fileName;
		const bool copied = CopyFileA(item.tempZip.c_str(), destZip.c_str(), FALSE) != FALSE;
		DeleteFileA(item.tempZip.c_str());

		if (!copied)
		{
			LOG_ERROR("RepoList: failed copying %s into %s", item.label.c_str(), destZip.c_str());
			outError = "Could not install mod into mods\\.";
			PushToast(ToastKind::Error, item.label, outError);
			return false;
		}

		RepoList::RecordInstalledPack(GetModRootPath(), item.meta.url, fileName);
		g_pendingModsRescan.store(true);
		LOG("RepoList: installed mod %s from repo.txt into %s", item.label.c_str(), destZip.c_str());
		PushToast(ToastKind::Success, item.label, "Installed mod from repo.txt.",
			"Installed mod " + item.label + " from repo.txt.");
		return true;
	}

	CreateDirectoryTree(AddonManager::Root());

	const bool ok = ExtractZipIntoAddonFolder(item.tempZip, item.targetFolder, outError);
	DeleteFileA(item.tempZip.c_str());

	if (!ok)
	{
		LOG_ERROR("RepoList: failed installing %s: %s", item.label.c_str(), outError.c_str());
		PushToast(ToastKind::Error, item.label, outError);
		return false;
	}

	SourceMeta saved = item.meta;
	if (saved.sha256.empty())
		saved.sha256 = item.actualSha;
	WriteSourceMeta(item.targetFolder, saved);

	bool isLuaOnly = false;
	std::vector<uint8_t> iniBytes;
	if (ReadWholeFile(item.targetFolder + "\\" + kManifestName, iniBytes))
	{
		const AddonManifest manifest = AddonManifest::Parse(
			std::string(iniBytes.begin(), iniBytes.end()), LeafOf(item.targetFolder));
		isLuaOnly = manifest.IsLua() && !manifest.IsNative() && manifest.modules.empty();
	}

	g_pendingLuaReload.store(true);
	LOG("RepoList: installed add-on %s into %s", item.label.c_str(), item.targetFolder.c_str());
	PushToast(ToastKind::Success, item.label,
		isLuaOnly
			? "Installed add-on."
			: "Installed add-on. Restart UNI2 to apply.",
		"Installed add-on " + item.label + ".");
	return true;
}

bool IsRepoEntryInstalled(const std::vector<InstalledSnapshot>& installed, const RepoList::Entry& entry,
	const std::string& resolvedId)
{
	if (RepoList::IsRecordedPackInstalled(GetModRootPath(), GameModsRoot(), entry.url))
		return true;

	for (const InstalledSnapshot& snap : installed)
	{
		if (entry.kind == RepoList::Kind::GitHubRepo)
		{
			if (!snap.githubUrl.empty() && AddonCatalog::IsSameGitHubRepo(snap.githubUrl, entry.url))
				return true;

			if (!resolvedId.empty() && TextList::SameNoCase(snap.id, resolvedId))
				return true;
		}
		else if (!snap.githubUrl.empty() && TextList::SameNoCase(snap.githubUrl, entry.url))
		{
			return true;
		}
	}

	return false;
}

enum class RepoOutcome { Installed, AlreadyThere, AwaitingReview, Failed };

std::string TempZipPath(const std::string& prefix)
{
	char tempDir[MAX_PATH] = {};
	GetTempPathA(MAX_PATH, tempDir);
	return std::string(tempDir) + prefix + std::to_string(GetTickCount()) + ".zip";
}

bool VerifyChecksum(const std::string& zip, const std::string& expected, std::string& outActual,
	std::vector<std::string>& outWarnings, std::string& outError)
{
	if (!Http::Sha256OfFile(zip, outActual, outError))
		return false;

	if (expected.empty())
	{
		outWarnings.push_back("Release manifest has no SHA-256 checksum (integrity not verified).");
		return true;
	}

	if (!AddonCatalog::IsValidSha256Hex(expected))
	{
		outWarnings.push_back("Release manifest has a malformed SHA-256 checksum.");
		return true;
	}

	if (TextList::SameNoCase(outActual, expected))
		return true;

	outError = "SHA-256 mismatch - file may be corrupted.";
	return false;
}

RepoOutcome InstallFromGitHub(const RepoList::Entry& entry, const std::vector<InstalledSnapshot>& installed,
	bool ownRelease, std::string& outError)
{
	AddonCatalog::ReleaseManifest manifest;

	if (!AddonReleaseFetch::Manifest(AddonCacheFolder(), entry.url, manifest, outError))
		return RepoOutcome::Failed;

	if (IsRepoEntryInstalled(installed, entry, manifest.id))
		return RepoOutcome::AlreadyThere;

	if (!AddonCatalog::IsTrustedGitHubUrl(manifest.downloadUrl))
	{
		outError = "Untrusted or non-HTTPS download URL.";
		return RepoOutcome::Failed;
	}

	const std::string tempZip = TempZipPath("uni2_repo_" + SanitizeFileName(entry.repo, "addon") + "_");
	std::vector<std::string> checksumWarnings;
	std::vector<std::string> contentWarnings;
	std::vector<std::string> names;
	std::string actualSha;

	if (!Http::Download(manifest.downloadUrl, tempZip, nullptr, outError) ||
		!VerifyChecksum(tempZip, manifest.sha256, actualSha, checksumWarnings, outError) ||
		!InspectZipForUpdate(tempZip, names, contentWarnings, outError, false))
	{
		DeleteFileA(tempZip.c_str());
		return RepoOutcome::Failed;
	}

	const std::string folderName = SanitizeFileName(manifest.folder, entry.repo);
	const std::string packName = manifest.assetName.empty() ? LeafOf(manifest.downloadUrl) : manifest.assetName;

	PendingConfirm item;
	item.isRepoInstall = true;
	item.isFileMod = !ZipHasAddonManifest(names);
	item.label = manifest.name.empty() ? entry.repo : manifest.name;
	item.tempZip = tempZip;
	item.actualSha = actualSha;
	item.targetFolder = AddonManager::Root() + "\\" + folderName;
	item.packFileName = packName.empty() ? (folderName + ".zip") : packName;
	item.meta.url = entry.url;
	item.meta.tag = manifest.tag;
	item.meta.version = manifest.version;
	item.meta.sha256 = manifest.sha256;
	item.meta.source = "github";
	item.meta.id = manifest.id;
	item.warnings = checksumWarnings;

	if (!ownRelease)
		item.warnings.insert(item.warnings.end(), contentWarnings.begin(), contentWarnings.end());

	if (item.warnings.empty())
		return FinalizeRepoInstall(item, outError) ? RepoOutcome::Installed : RepoOutcome::Failed;

	std::lock_guard<std::mutex> lock(g_lock);
	g_confirmQueue.push_back(std::move(item));
	return RepoOutcome::AwaitingReview;
}

bool SyncRepoFileInGame(const std::vector<InstalledSnapshot>& installed)
{
	const std::vector<RepoList::Entry> entries = RepoList::LoadFromDirectories({ GetModDirectory() });
	if (entries.empty())
		return false;

	bool queuedConfirm = false;

	for (const RepoList::Entry& entry : entries)
	{
		if (IsRepoEntryInstalled(installed, entry, std::string()))
			continue;

		if (!MarkRepoAttempted(entry.url))
			continue;

		if (entry.kind == RepoList::Kind::GitHubRepo)
		{
			std::string err;
			const RepoOutcome outcome = InstallFromGitHub(entry, installed, false, err);

			if (outcome == RepoOutcome::Failed)
				LOG_WARN("RepoList: %s: %s", entry.url.c_str(), err.c_str());

			queuedConfirm |= outcome == RepoOutcome::AwaitingReview;
			continue;
		}

		if (!AddonCatalog::IsHttpsUrl(entry.url))
			continue;

		std::string driveId;
		const bool isDrive = ParseGoogleDriveId(entry.url, driveId);
		const std::string tempZip = TempZipPath("uni2_repo_url_");
		std::string err;

		const bool downloaded = isDrive
			? DownloadGoogleDriveFile(driveId, tempZip, err)
			: Http::Download(entry.url, tempZip, nullptr, err);

		if (!downloaded)
		{
			DeleteFileA(tempZip.c_str());
			LOG_WARN("RepoList: download failed for %s: %s", entry.url.c_str(), err.c_str());
			continue;
		}

		std::vector<std::string> warnings;
		warnings.push_back("Direct archive download without a signed release manifest or SHA-256 checksum.");

		std::vector<std::string> names;
		if (!InspectZipForUpdate(tempZip, names, warnings, err, false))
		{
			DeleteFileA(tempZip.c_str());
			LOG_WARN("RepoList: package check failed for %s: %s", entry.url.c_str(), err.c_str());
			continue;
		}

		std::string actualSha;
		Http::Sha256OfFile(tempZip, actualSha, err);

		const bool hasAddon = ZipHasAddonManifest(names);
		const std::string fallback = isDrive ? "RepoMod" : SanitizeFileName(StemOf(entry.url), "RepoMod");

		PendingConfirm item;
		item.isRepoInstall = true;
		item.isFileMod = !hasAddon;
		item.label = isDrive ? "Google Drive (repo.txt)" : (fallback + " (repo.txt)");
		item.tempZip = tempZip;
		item.actualSha = actualSha;
		item.targetFolder = AddonManager::Root() + "\\" + fallback;
		item.packFileName = fallback + ".zip";
		item.meta.url = entry.url;
		item.meta.source = "url";
		item.warnings = std::move(warnings);

		{
			std::lock_guard<std::mutex> lock(g_lock);
			g_confirmQueue.push_back(std::move(item));
		}
		queuedConfirm = true;
	}

	return queuedConfirm;
}

bool ExtractZipIntoAddonFolder(const std::string& zipPath, const std::string& targetFolder, std::string& outError)
{
	std::vector<std::string> names;
	std::vector<std::string> ignored;
	if (!InspectZipForUpdate(zipPath, names, ignored, outError))
		return false;

	char tempDir[MAX_PATH] = {};
	GetTempPathA(MAX_PATH, tempDir);
	const std::string stage = std::string(tempDir) + "uni2_ingame_addon_" + std::to_string(GetTickCount());
	CreateDirectoryA(stage.c_str(), nullptr);

	int files = 0;
	char note[192] = {};
	if (!ZipArchive::Extract(zipPath, stage, files, note, sizeof(note)))
	{
		DeleteTree(stage);
		outError = note;
		return false;
	}

	const std::string shared = SharedZipRoot(names);
	const std::string inspectRoot = shared.empty() ? stage : (stage + "\\" + shared);

	if (!CheckNoReparsePoints(inspectRoot, outError))
	{
		DeleteTree(stage);
		return false;
	}

	std::vector<std::string> foundAddons;
	FindAddonDirs(inspectRoot, 0, foundAddons);
	const std::string copyFrom = foundAddons.size() == 1 ? foundAddons[0] : inspectRoot;

	CreateDirectoryA(targetFolder.c_str(), nullptr);
	int copied = 0;
	const bool ok = CopyDirectoryTree(copyFrom, targetFolder, copied);
	DeleteTree(stage);

	if (!ok)
	{
		outError = "Failed copying updated files into " + targetFolder + ".";
		return false;
	}

	return true;
}

std::vector<InstalledSnapshot> TakeInstalledSnapshots()
{
	std::vector<InstalledSnapshot> out;

	for (const AddonManager::Record& record : AddonManager::All())
	{
		SourceMeta meta;
		ReadSourceMeta(record.folder, meta);

		InstalledSnapshot snap;
		snap.id = record.manifest.id;
		snap.name = record.manifest.name;
		snap.folder = record.folder;
		snap.folderName = LeafOf(record.folder);
		snap.githubUrl = !meta.url.empty() ? meta.url : record.manifest.url;
		snap.version = !record.manifest.version.empty() ? record.manifest.version : meta.version;
		snap.tag = meta.tag;
		snap.sha256 = meta.sha256;
		snap.isLuaOnly = record.manifest.IsLua() && !record.manifest.IsNative() && record.manifest.modules.empty();
		snap.hasModules = !record.manifest.modules.empty();
		out.push_back(std::move(snap));
	}

	return out;
}

DWORD WINAPI RunCheckThread(LPVOID param)
{
	const uintptr_t flags = reinterpret_cast<uintptr_t>(param);
	const bool openOnFound = (flags & 1u) != 0;
	const bool manualCheck = (flags & 2u) != 0;
	const std::vector<InstalledSnapshot> installed = TakeInstalledSnapshots();
	const bool queuedRepoConfirm = SyncRepoFileInGame(installed);

	if (!manualCheck && !g_modVals.checkAddonUpdates)
	{
		if (queuedRepoConfirm && openOnFound)
			g_pendingAnnounce.store(true);
		g_checking.store(false);
		return 0;
	}

	if (installed.empty())
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_updates.clear();
		g_statusText = queuedRepoConfirm ? "Add-ons from repo.txt awaiting confirmation." : "No add-ons installed.";
		if (queuedRepoConfirm && openOnFound)
			g_pendingAnnounce.store(true);
		g_checking.store(false);
		return 0;
	}

	bool needOfficialManifest = false;
	for (const InstalledSnapshot& snap : installed)
	{
		if (snap.githubUrl.empty() || AddonCatalog::IsSameGitHubRepo(snap.githubUrl, kOfficialRepoUrl))
		{
			needOfficialManifest = true;
			break;
		}
	}

	std::vector<AddonCatalog::CatalogItem> officialCatalog;
	if (needOfficialManifest)
	{
		GitHubRelease::Release hostRelease;
		std::string err;
		if (GitHubRelease::FetchLatest(hostRelease, err))
		{
			if (const GitHubRelease::Asset* const asset = hostRelease.FindAsset(kCatalogAssetName))
			{
				std::string json;
				if (AddonReleaseFetch::AssetText(AddonCacheFolder(), kOfficialRepoUrl, *asset, json))
					AddonCatalog::ParseCatalogManifestJson(json, &hostRelease, officialCatalog);
			}
		}
	}

	std::vector<AvailableUpdate> found;

	for (const InstalledSnapshot& snap : installed)
	{
		if (snap.githubUrl.empty() || AddonCatalog::IsSameGitHubRepo(snap.githubUrl, kOfficialRepoUrl))
		{
			for (const AddonCatalog::CatalogItem& cat : officialCatalog)
			{
				if (!TextList::SameNoCase(cat.id, snap.id) || !TextList::SameNoCase(cat.source, "release"))
					continue;

				if (!cat.resolved || cat.downloadUrl.empty())
					break;

				if (!AddonCatalog::NeedsUpdate(snap.version, snap.tag, snap.sha256,
					cat.version, cat.tag, cat.sha256))
				{
					break;
				}

				AvailableUpdate upd;
				upd.id = snap.id;
				upd.name = snap.name;
				upd.folder = snap.folder;
				upd.folderName = snap.folderName;
				upd.currentVersion = snap.version.empty() ? "?" : snap.version;
				upd.latestVersion = cat.version.empty() ? cat.tag : cat.version;
				upd.latestTag = cat.tag;
				upd.downloadUrl = cat.downloadUrl;
				upd.sha256 = cat.sha256;
				upd.repoUrl = cat.repo.empty() ? std::string(kOfficialRepoUrl) : cat.repo;
				upd.releasePage = ReleasePageUrl(upd.repoUrl, cat.tag);
				upd.sourceKind = "release";
				upd.isLuaOnly = snap.isLuaOnly;
				upd.hasModules = snap.hasModules;
				found.push_back(std::move(upd));
				break;
			}

			continue;
		}

		AddonCatalog::ReleaseManifest manifest;
		std::string err;
		if (!AddonReleaseFetch::Manifest(AddonCacheFolder(), snap.githubUrl, manifest, err))
			continue;

		if (!AddonCatalog::NeedsUpdate(snap.version, snap.tag, snap.sha256,
			manifest.version, manifest.tag, manifest.sha256))
		{
			continue;
		}

		AvailableUpdate upd;
		upd.id = snap.id;
		upd.name = snap.name;
		upd.folder = snap.folder;
		upd.folderName = snap.folderName;
		upd.currentVersion = snap.version.empty() ? "?" : snap.version;
		upd.latestVersion = manifest.version.empty() ? manifest.tag : manifest.version;
		upd.latestTag = manifest.tag;
		upd.downloadUrl = manifest.downloadUrl;
		upd.sha256 = manifest.sha256;
		upd.repoUrl = snap.githubUrl;
		upd.releasePage = ReleasePageUrl(snap.githubUrl, manifest.tag);
		upd.sourceKind = "github";
		upd.isLuaOnly = snap.isLuaOnly;
		upd.hasModules = snap.hasModules;
		found.push_back(std::move(upd));
	}

	const int count = static_cast<int>(found.size());
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_updates = std::move(found);
		g_statusText = count == 0
			? "All add-ons are up to date."
			: (std::to_string(count) + " add-on update(s) available.");
	}

	LOG("AddonUpdateCheck: checked %d installed add-on(s), %d update(s) available",
		static_cast<int>(installed.size()), count);

	if ((count > 0 || queuedRepoConfirm) && openOnFound)
		g_pendingAnnounce.store(true);

	g_checking.store(false);
	return 0;
}

void FailUpdate(int index, const std::string& status)
{
	std::lock_guard<std::mutex> lock(g_lock);

	if (index < 0 || index >= static_cast<int>(g_updates.size()))
		return;

	g_updates[index].updating = false;
	g_updates[index].failed = true;
	g_updates[index].status = status;
}

void FinalizeConfirmedInstall(int index, const std::string& tempZip, const std::string& actualSha)
{
	AvailableUpdate snap;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (index < 0 || index >= static_cast<int>(g_updates.size()))
		{
			DeleteFileA(tempZip.c_str());
			return;
		}
		g_updates[index].updating = true;
		g_updates[index].failed = false;
		g_updates[index].status = "Installing...";
		snap = g_updates[index];
	}

	std::string error;
	const bool ok = ExtractZipIntoAddonFolder(tempZip, snap.folder, error);
	DeleteFileA(tempZip.c_str());

	if (!ok)
	{
		FailUpdate(index, error);
		PushToast(ToastKind::Error, snap.name, error);
		return;
	}

	SourceMeta meta;
	meta.url = snap.repoUrl;
	meta.tag = snap.latestTag;
	meta.version = snap.latestVersion;
	meta.sha256 = !snap.sha256.empty() ? snap.sha256 : actualSha;
	meta.source = snap.sourceKind;
	meta.id = snap.id;
	WriteSourceMeta(snap.folder, meta);

	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (index >= 0 && index < static_cast<int>(g_updates.size()))
		{
			g_updates[index].updating = false;
			g_updates[index].updated = true;
			g_updates[index].requiresRestart = !snap.isLuaOnly;
			g_updates[index].status = snap.isLuaOnly
				? ("Updated to v" + snap.latestVersion + " (reloaded).")
				: ("Updated to v" + snap.latestVersion + " (restart UNI2 to apply).");
		}
	}

	if (snap.isLuaOnly)
		g_pendingLuaReload.store(true);

	LOG("AddonUpdateCheck: updated %s to v%s", snap.name.c_str(), snap.latestVersion.c_str());
	PushToast(ToastKind::Success, snap.name,
		snap.isLuaOnly
			? ("Updated to v" + snap.latestVersion + ".")
			: ("Updated to v" + snap.latestVersion + ". Restart UNI2 to apply."));
}

void DownloadAndApplySingle(int index)
{
	AvailableUpdate snap;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (index < 0 || index >= static_cast<int>(g_updates.size()))
			return;
		if (g_updates[index].updated || g_updates[index].updating)
			return;
		g_updates[index].updating = true;
		g_updates[index].failed = false;
		g_updates[index].status = "Downloading...";
		snap = g_updates[index];
	}

	if (!AddonCatalog::IsTrustedGitHubUrl(snap.downloadUrl))
	{
		FailUpdate(index, "Untrusted or non-HTTPS download URL.");
		return;
	}

	const std::string tempZip = TempZipPath("uni2_upd_" + SanitizeFileName(snap.id, "addon") + "_");

	std::string error;
	if (!Http::Download(snap.downloadUrl, tempZip, nullptr, error))
	{
		DeleteFileA(tempZip.c_str());
		FailUpdate(index, "Download failed: " + error);
		return;
	}

	std::vector<std::string> warnings;
	std::string actualSha;
	if (!VerifyChecksum(tempZip, snap.sha256, actualSha, warnings, error))
	{
		DeleteFileA(tempZip.c_str());
		FailUpdate(index, error);
		return;
	}

	std::vector<std::string> names;
	std::vector<std::string> contentWarnings;
	if (!InspectZipForUpdate(tempZip, names, contentWarnings, error))
	{
		DeleteFileA(tempZip.c_str());
		FailUpdate(index, error);
		return;
	}

	const bool verifiedOwnRelease = warnings.empty() &&
		AddonCatalog::IsSameGitHubOwner(snap.repoUrl, kOfficialRepoUrl);

	if (!verifiedOwnRelease)
		warnings.insert(warnings.end(), contentWarnings.begin(), contentWarnings.end());

	if (!warnings.empty())
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (index >= 0 && index < static_cast<int>(g_updates.size()))
		{
			g_updates[index].updating = false;
			g_updates[index].status = "Validation warning - review below to continue.";
		}
		PendingConfirm confirm;
		confirm.updateIndex = index;
		confirm.label = snap.name;
		confirm.tempZip = tempZip;
		confirm.actualSha = actualSha;
		confirm.warnings = std::move(warnings);
		g_confirmQueue.push_back(std::move(confirm));
		g_popupOpen.store(true);
		return;
	}

	FinalizeConfirmedInstall(index, tempZip, actualSha);
}

void BeginUpdateIndex(int index)
{
	if (g_updating.exchange(true))
		return;

	std::thread([index]()
	{
		DownloadAndApplySingle(index);
		g_updating.store(false);
	}).detach();
}

void BeginUpdateAll()
{
	if (g_updating.exchange(true))
		return;

	int count = 0;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		count = static_cast<int>(g_updates.size());
	}

	std::thread([count]()
	{
		for (int i = 0; i < count; ++i)
			DownloadAndApplySingle(i);
		g_updating.store(false);
	}).detach();
}

AddonUpdateCheck::InstallState StateOf(RepoOutcome outcome)
{
	switch (outcome)
	{
	case RepoOutcome::Failed:
		return AddonUpdateCheck::InstallState::Failed;
	case RepoOutcome::AwaitingReview:
		return AddonUpdateCheck::InstallState::AwaitingReview;
	default:
		return AddonUpdateCheck::InstallState::Installed;
	}
}

void ClearReview()
{
	AddonUpdateCheck::InstallState waiting = AddonUpdateCheck::InstallState::AwaitingReview;
	g_installState.compare_exchange_strong(waiting, AddonUpdateCheck::InstallState::Installed);
}

void InstallOwnRelease(const std::string& url)
{
	RepoList::Entry entry;
	entry.url = url;
	entry.kind = RepoList::Kind::GitHubRepo;

	std::string error;
	RepoOutcome outcome = RepoOutcome::Failed;

	if (AddonCatalog::ParseGitHubRepo(url, entry.owner, entry.repo))
		outcome = InstallFromGitHub(entry, {}, true, error);

	if (outcome == RepoOutcome::Failed)
		LOG_WARN("AddonUpdateCheck: %s was not installed: %s", url.c_str(), error.c_str());

	if (outcome == RepoOutcome::AwaitingReview)
		g_popupOpen.store(true);

	g_installState.store(StateOf(outcome));
}

void ResolveTopConfirm(bool allow)
{
	PendingConfirm item;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_confirmQueue.empty())
			return;
		item = std::move(g_confirmQueue.front());
		g_confirmQueue.pop_front();
	}

	if (!allow)
	{
		DeleteFileA(item.tempZip.c_str());
		if (!item.isRepoInstall)
		{
			std::lock_guard<std::mutex> lock(g_lock);
			if (item.updateIndex >= 0 && item.updateIndex < static_cast<int>(g_updates.size()))
				g_updates[item.updateIndex].status = "Update cancelled.";
		}
		return;
	}

	if (g_updating.exchange(true))
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_confirmQueue.push_front(std::move(item));
		return;
	}

	std::thread([item]()
	{
		std::string error;

		if (item.isRepoInstall && FinalizeRepoInstall(item, error))
			ClearReview();
		else if (!item.isRepoInstall)
			FinalizeConfirmedInstall(item.updateIndex, item.tempZip, item.actualSha);
		g_updating.store(false);
	}).detach();
}

int IndexOfUpdate(const std::string& id)
{
	for (size_t i = 0; i < g_updates.size(); ++i)
	{
		if (TextList::SameNoCase(g_updates[i].id, id))
			return static_cast<int>(i);
	}

	return -1;
}

void LaunchCheck(bool openOnFound, bool manualCheck)
{
	if (g_checking.exchange(true))
		return;

	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (manualCheck)
			g_repoAttempted.clear();
		g_statusText = "Checking add-on releases...";
	}

	const uintptr_t flags = (openOnFound ? 1u : 0u) | (manualCheck ? 2u : 0u);
	const HANDLE thread = CreateThread(nullptr, 0, &RunCheckThread,
		reinterpret_cast<LPVOID>(flags), 0, nullptr);

	if (thread != nullptr)
	{
		SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
		CloseHandle(thread);
		return;
	}

	g_checking.store(false);
}

}

void AddonUpdateCheck::Start()
{
	const bool hasRepo = RepoList::HasEntriesIn(GetModDirectory());
	if (!hasRepo && (!g_modVals.checkAddonUpdates || AddonManager::Count() == 0))
		return;

	LaunchCheck(true, false);
}

void AddonUpdateCheck::CheckNow()
{
	LaunchCheck(true, true);
}

void AddonUpdateCheck::Install(const std::string& url)
{
	if (g_updating.exchange(true))
		return;

	g_installState.store(InstallState::Working);

	std::thread([url]()
	{
		InstallOwnRelease(url);
		g_updating.store(false);
	}).detach();
}

AddonUpdateCheck::InstallState AddonUpdateCheck::LastInstall()
{
	return g_installState.load();
}

void AddonUpdateCheck::Update(const std::string& id)
{
	int index = -1;
	{
		std::lock_guard<std::mutex> lock(g_lock);

		if (!g_confirmQueue.empty())
		{
			g_popupOpen.store(true);
			return;
		}

		index = IndexOfUpdate(id);
	}

	if (index >= 0)
		BeginUpdateIndex(index);
}

AddonUpdateCheck::UpdateState AddonUpdateCheck::UpdateOf(const std::string& id)
{
	std::lock_guard<std::mutex> lock(g_lock);
	const int index = IndexOfUpdate(id);

	if (index < 0)
		return UpdateState::None;

	const AvailableUpdate& update = g_updates[index];

	if (update.updated)
		return UpdateState::Applied;

	if (update.updating)
		return UpdateState::Working;

	return update.failed ? UpdateState::Failed : UpdateState::Available;
}

void AddonUpdateCheck::Shutdown()
{
	std::lock_guard<std::mutex> lock(g_lock);
	for (const PendingConfirm& item : g_confirmQueue)
		DeleteFileA(item.tempZip.c_str());
	g_confirmQueue.clear();
	g_popupOpen.store(false);
}

void AddonUpdateCheck::OnFrame()
{
	if (g_pendingLuaReload.exchange(false))
		AddonManager::ReloadLua();

	if (g_pendingModsRescan.exchange(false))
		ModPacks::RequestScan();

	std::deque<QueuedToast> toasts;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		toasts.swap(g_toastQueue);
	}

	for (const QueuedToast& t : toasts)
	{
		Toast::Show(t.kind, t.title.c_str(), "%s", t.text.c_str());
		if (!t.barText.empty())
			NotificationBar::Add("%s", t.barText.c_str());
	}

	if (g_pendingAnnounce.load() && !GameState::IsInMatch())
	{
		if (g_pendingAnnounce.exchange(false))
		{
			int count = 0;
			int confirmCount = 0;
			std::string firstName;
			std::string firstVer;
			{
				std::lock_guard<std::mutex> lock(g_lock);
				count = static_cast<int>(g_updates.size());
				confirmCount = static_cast<int>(g_confirmQueue.size());
				if (count > 0)
				{
					firstName = g_updates[0].name;
					firstVer = g_updates[0].latestVersion;
				}
			}

			if (count > 0 || confirmCount > 0)
			{
				g_popupOpen.store(true);
				if (count == 1)
				{
					const std::string msg = firstName + " v" + firstVer + " is available.";
					Toast::Show(ToastKind::Info, Tr("Add-on update available"), "%s", msg.c_str());
					NotificationBar::Add("Add-on update available: %s", msg.c_str());
				}
				else if (count > 1)
				{
					const std::string msg = std::to_string(count) + " add-on updates are available.";
					Toast::Show(ToastKind::Info, Tr("Add-on updates available"), "%s", msg.c_str());
					NotificationBar::Add("%s", msg.c_str());
				}
				else if (confirmCount > 0)
				{
					const std::string msg = std::to_string(confirmCount) + " package(s) from repo.txt need confirmation.";
					Toast::Show(ToastKind::Warning, Tr("Add-on Updates"), "%s", msg.c_str());
					NotificationBar::Add("%s", msg.c_str());
				}
			}
		}
	}
}

void AddonUpdateCheck::DrawOverlay()
{
	if (!g_popupOpen.load())
		return;

	const ImGuiIO& io = ImGui::GetIO();
	ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
		ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(Ui::Scaled(560.0f, 380.0f), ImGuiCond_FirstUseEver);

	bool open = true;
	if (!ImGui::Begin(TrLabel("Add-on Updates"), &open, ImGuiWindowFlags_NoCollapse))
	{
		ImGui::End();
		if (!open)
			g_popupOpen.store(false);
		return;
	}

	std::vector<AvailableUpdate> updates;
	bool hasConfirm = false;
	PendingConfirm topConfirm;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		updates = g_updates;
		if (!g_confirmQueue.empty())
		{
			hasConfirm = true;
			topConfirm = g_confirmQueue.front();
		}
	}

	const bool busy = g_updating.load();
	bool anyPendingUpdate = false;
	bool anyNeedsRestart = false;

	UiText::Muted("%s", Tr("Newer add-on releases were found on GitHub."));
	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (updates.empty())
	{
		if (hasConfirm)
			UiText::Muted("%s", Tr("Review the pending repo.txt package below before installing."));
		else
			UiText::Good("%s", Tr("All add-ons are up to date."));
	}
	else
	{
		for (int i = 0; i < static_cast<int>(updates.size()); ++i)
		{
			const AvailableUpdate& u = updates[i];
			if (!u.updated)
				anyPendingUpdate = true;
			if (u.requiresRestart)
				anyNeedsRestart = true;

			ImGui::PushID(i);
			ImGui::Text("%s", u.name.c_str());
			ImGui::SameLine();

			if (AddonCatalog::IsSameVersion(u.currentVersion, u.latestVersion))
				UiText::Muted("v%s - %s", u.latestVersion.c_str(), Tr("the installed files are different, update again"));
			else
				UiText::Muted("v%s -> v%s", u.currentVersion.c_str(), u.latestVersion.c_str());

			ImGui::BeginDisabled(busy || u.updating || u.updated || hasConfirm);
			if (ImGui::SmallButton(u.updated ? TrLabel("Updated") : TrLabel("Update")))
				BeginUpdateIndex(i);
			ImGui::EndDisabled();

			ImGui::SameLine();
			if (ImGui::SmallButton(TrLabel("Release")) && AddonCatalog::IsTrustedGitHubUrl(u.releasePage))
				ShellOpen::Open(u.releasePage);

			if (!u.status.empty())
			{
				if (u.updated)
					UiText::Good("%s", u.status.c_str());
				else
					UiText::Warn("%s", u.status.c_str());
			}

			ImGui::Spacing();
			ImGui::PopID();
		}
	}

	if (hasConfirm)
	{
		ImGui::Separator();
		ImGui::Spacing();
		UiText::Warn("%s: %s", Tr("Validation warning"), topConfirm.label.c_str());

		for (const std::string& w : topConfirm.warnings)
			ImGui::BulletText("%s", w.c_str());

		ImGui::Spacing();
		if (ImGui::Button(TrLabel("Cancel")))
			ResolveTopConfirm(false);

		ImGui::SameLine();
		if (ImGui::Button(TrLabel("Install anyway")))
			ResolveTopConfirm(true);

		ImGui::Spacing();
	}

	if (anyNeedsRestart)
		UiText::Warn("%s", Tr("Restart UNI2 to apply native or asset add-on updates."));

	ImGui::Separator();
	ImGui::Spacing();

	ImGui::BeginDisabled(busy || !anyPendingUpdate || hasConfirm);
	if (ImGui::Button(TrLabel("Update all")))
		BeginUpdateAll();
	ImGui::EndDisabled();

	ImGui::SameLine();
	if (ImGui::Button(TrLabel("Later")))
		open = false;

	ImGui::Spacing();
	if (ImGui::Checkbox(TrLabel("Check for add-on updates on start"), &g_modVals.checkAddonUpdates))
		Settings::SaveInt("Mod", "CheckAddonUpdates", g_modVals.checkAddonUpdates ? 1 : 0);

	ImGui::End();

	if (!open)
		g_popupOpen.store(false);
}

bool AddonUpdateCheck::IsChecking()
{
	return g_checking.load();
}

bool AddonUpdateCheck::IsUpdating()
{
	return g_updating.load();
}

bool AddonUpdateCheck::HasUpdates()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_confirmQueue.empty())
		return true;
	for (const AvailableUpdate& u : g_updates)
	{
		if (!u.updated)
			return true;
	}
	return false;
}

int AddonUpdateCheck::UpdateCount()
{
	std::lock_guard<std::mutex> lock(g_lock);
	int count = 0;
	for (const AvailableUpdate& u : g_updates)
	{
		if (!u.updated)
			++count;
	}
	return count;
}

std::string AddonUpdateCheck::GetStatusText()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_statusText;
}

bool AddonUpdateCheck::IsPopupOpen()
{
	return g_popupOpen.load();
}

void AddonUpdateCheck::OpenPopup()
{
	g_popupOpen.store(true);
}

void AddonUpdateCheck::ClosePopup()
{
	g_popupOpen.store(false);
}
