#include "Game/Files/ModFiles.h"

#include "Core/Config/Features.h"
#include "Core/info.h"
#include "Core/FileIndex.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Files/DataSearchPath.h"
#include "Game/Files/ModFileFilter.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Patches/PatchTutorial.h"
#include "Game/Customize/PortraitLayer.h"
#include "Game/Files/ModPacks.h"
#include "Game/Audio/BgmOverride.h"
#include "Game/Audio/BgmPicker.h"
#include "Game/Audio/RivalVoice.h"
#include "Game/Characters/CharaRoster.h"
#include "Game/Characters/LockedCards.h"
#include "Game/Audio/SoundPacks.h"
#include "Game/Audio/UserMusic.h"
#include "Game/Missions/Missions.h"
#include "Game/Stages/BgListOverride.h"
#include "Hooks/GameHook.h"
#include "Hooks/HookManager.h"

#include <Windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

using CreateFileA_t = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD,
	HANDLE);
using GetFileAttributesA_t = DWORD(WINAPI*)(LPCSTR);
using CreateFileW_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD,
	HANDLE);
using GetFileAttributesW_t = DWORD(WINAPI*)(LPCWSTR);

GameHook<CreateFileA_t> g_createFileAHook("CreateFileA");
GameHook<GetFileAttributesA_t> g_getFileAttributesAHook("GetFileAttributesA");
GameHook<CreateFileW_t> g_createFileWHook("CreateFileW");
GameHook<GetFileAttributesW_t> g_getFileAttributesWHook("GetFileAttributesW");

FileIndex g_files;
SRWLOCK g_filesLock = SRWLOCK_INIT;
std::string g_root;
std::string g_gameRoot;
std::string g_probeRoot;
char g_status[160] = "not started";
volatile long g_hits = 0;
volatile long g_misses = 0;
volatile long g_soundHits = 0;
volatile long g_stageLines = 0;
volatile long g_loadStage = -1;
long g_loadFiles = 0;
DWORD g_loadFirst = 0;
DWORD g_loadLast = 0;
char g_loadStatus[160] = "no ported stage has loaded yet";
volatile long g_indexed = 0;
volatile long g_userFileCount = 0;
bool g_hasLanguageEntries = false;
char g_languageRoot[32] = {};

constexpr long kLoggedRedirects = 16;
constexpr long kLoggedMisses = 16;
constexpr long kLoggedStages = 400;
constexpr int kFirstPortedStage = 28;
constexpr DWORD kLoadQuietMs = 500;

constexpr const char* kProbeFolder = "Ask";
constexpr DWORD kSettleMs = 500;

HANDLE g_watch[3] = { INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE };
DWORD g_stirredAt = 0;
bool g_stirred = false;
bool g_packsStirred = false;
volatile long g_revision = 0;
uint64_t g_fingerprint = 0;

constexpr const char* kStageSettingsLeaf = "\\settings.ini";
bool g_slotsLogged = false;

constexpr const char* kLanguageRoots[] = {
	"___st", "___english", "___french", "___german", "___italian",
	"___korean", "___spanish", "___s_chinese", "___t_chinese"
};

std::string Normalise(const char* path)
{
	if (path == nullptr || path[0] == 0)
		return std::string();

	std::string key = FileIndex::Key(path, strlen(path));

	if (!g_gameRoot.empty() && key.compare(0, g_gameRoot.size(), g_gameRoot) == 0)
		key.erase(0, g_gameRoot.size());

	if (!g_probeRoot.empty() && key.compare(0, g_probeRoot.size(), g_probeRoot) == 0)
		key.erase(0, g_probeRoot.size());

	while (key.compare(0, 2, ".\\") == 0)
		key.erase(0, 2);

	while (!key.empty() && key[0] == '\\')
		key.erase(0, 1);

	return key;
}

std::string WithoutLanguage(const std::string& key)
{
	if (key.compare(0, 3, "___") != 0)
		return std::string();

	size_t separator = key.find('\\');

	if (separator == std::string::npos)
		return std::string();

	if (key.compare(0, separator, "___region") == 0)
	{
		separator = key.find('\\', separator + 1);

		if (separator == std::string::npos)
			return std::string();
	}

	return key.substr(separator + 1);
}

void RecordLanguageRoot(const std::string& key)
{
	if (g_languageRoot[0] != 0)
		return;

	const size_t separator = key.find('\\');

	if (separator == std::string::npos || separator >= sizeof(g_languageRoot))
		return;

	memcpy(g_languageRoot, key.c_str(), separator);
	LOG("ModFiles: the game asks for its data under '%s'", g_languageRoot);
}

const std::string* FindAcrossLanguages(const std::string& generic)
{
	if (!g_hasLanguageEntries)
		return nullptr;

	for (const char* root : kLanguageRoots)
	{
		const std::string* const found = g_files.Find(std::string(root) + "\\" + generic);

		if (found != nullptr)
			return found;
	}

	return nullptr;
}

void CloseLoad()
{
	const long stage = InterlockedExchange(&g_loadStage, -1);

	if (stage < 0)
		return;

	sprintf_s(g_loadStatus, "bg%03ld read %ld file(s) in %lu ms", stage, g_loadFiles,
		static_cast<unsigned long>(g_loadLast - g_loadFirst));

	LOG_DEBUG("ModFiles: %s", g_loadStatus);
}

void NoteLoad(int number)
{
	const DWORD now = GetTickCount();

	if (InterlockedCompareExchange(&g_loadStage, number, number) != number)
	{
		CloseLoad();

		InterlockedExchange(&g_loadStage, number);
		g_loadFirst = now;
		g_loadFiles = 0;
	}

	++g_loadFiles;
	g_loadLast = now;
}

bool NoteStage(const char* path, const std::string& key, const char* answer)
{
	const size_t at = key.compare(0, 3, "bg\\") == 0 ? 0 : key.find("\\bg\\");

	if (at == std::string::npos)
		return false;

	const size_t stage = at == 0 ? 3 : at + 4;
	const int number = key.compare(stage, 2, "bg") == 0
		? atoi(key.c_str() + stage + 2) : -1;

	if (number >= kFirstPortedStage)
		NoteLoad(number);

	if (key.compare(stage, 2, "bg") != 0 || atoi(key.c_str() + stage + 2) < kFirstPortedStage)
		return true;

	if (key.find('.', key.rfind('\\') + 1) == std::string::npos)
		return true;

	if (InterlockedIncrement(&g_stageLines) <= kLoggedStages)
		LOG_DEBUG("ModFiles: stage file %s - %s", path, answer);

	return true;
}

void NoteMiss(const char* path, const std::string& key)
{
	if (NoteStage(path, key, "nothing of ours answered it"))
		return;

	const bool bgmTable = (key == "bgm.txt" || EndsWithNoCase(key, "\\bgm.txt")) &&
		key.compare(0, 8, "uni2-im\\") != 0;
	const bool theme = key.size() > 4 && key.compare(key.size() - 4, 4, ".pat") == 0;
	const bool sound = key.compare(0, 3, "se\\") == 0;

	if (!bgmTable && !theme && !sound)
		return;

	if (!bgmTable && InterlockedIncrement(&g_misses) > kLoggedMisses)
		return;

	LOG("ModFiles: the game opened %s and nothing of ours answered it", path);
}

bool Lookup(const char* path, std::string& out)
{
	if (InterlockedCompareExchange(&g_indexed, 0, 0) == 0)
		return false;

	const std::string key = Normalise(path);

	if (key.empty())
		return false;

	AcquireSRWLockShared(&g_filesLock);

	if (g_files.Count() == 0)
	{
		ReleaseSRWLockShared(&g_filesLock);
		return false;
	}

	const bool localised = key.compare(0, 3, "___") == 0;

	if (localised)
		RecordLanguageRoot(key);

	const std::string* replacement = g_files.Find(key);

	if (replacement == nullptr && localised)
	{
		const std::string generic = WithoutLanguage(key);

		if (!generic.empty())
		{
			replacement = FindAcrossLanguages(generic);

			if (replacement == nullptr)
				replacement = g_files.Find(generic);
		}
	}

	if (replacement != nullptr)
		out = *replacement;

	ReleaseSRWLockShared(&g_filesLock);

	if (replacement == nullptr)
	{
		NoteMiss(path, key);
		return false;
	}

	const bool sound = key.compare(0, 3, "se\\") == 0;
	const bool bgmTable = key == "bgm\\bgm.txt" || EndsWithNoCase(key, "\\bgm\\bgm.txt");

	if (NoteStage(path, key, out.c_str()))
		return true;

	if (bgmTable || InterlockedIncrement(&g_hits) <= kLoggedRedirects ||
		(sound && InterlockedIncrement(&g_soundHits) <= kLoggedRedirects))
	{
		LOG("ModFiles: %s -> %s", path, out.c_str());
	}

	return true;
}

bool Answer(const char* path, std::string& out)
{
	if (GamePatches::FindUni1Look(path, out))
		return true;

	const GamePatches::Answer answer = GamePatches::Resolve(path, out);

	if (answer == GamePatches::Answer_Found)
		return true;

	if (answer == GamePatches::Answer_Missing)
	{
		const std::string key = FileIndex::Key(path, strlen(path));
		return LockedCards::Find(key, out) || PatchTutorial::Find(key, out);
	}

	return Lookup(path, out);
}

bool Redirect(const char* path, std::string& out)
{
	std::string answer;
	const bool found = Answer(path, answer);

	if (RivalVoice::Find(path, answer, out))
		return true;

	if (found)
		out = answer;

	return found;
}

HANDLE WINAPI HookedCreateFileA(LPCSTR fileName, DWORD access, DWORD share,
	LPSECURITY_ATTRIBUTES security, DWORD creation, DWORD flags, HANDLE templateFile)
{
	std::string replacement;

	if ((access & GENERIC_WRITE) == 0 && Redirect(fileName, replacement))
	{
		return g_createFileAHook.Original()(replacement.c_str(), access, share, security, creation, flags,
			templateFile);
	}

	return g_createFileAHook.Original()(fileName, access, share, security, creation, flags, templateFile);
}

DWORD WINAPI HookedGetFileAttributesA(LPCSTR fileName)
{
	std::string replacement;

	if (Redirect(fileName, replacement))
		return g_getFileAttributesAHook.Original()(replacement.c_str());

	return g_getFileAttributesAHook.Original()(fileName);
}

bool Narrow(LPCWSTR wide, std::string& out)
{
	if (InterlockedCompareExchange(&g_indexed, 0, 0) == 0 || wide == nullptr)
		return false;

	const int length = WideCharToMultiByte(CP_ACP, 0, wide, -1, nullptr, 0, nullptr, nullptr);

	if (length <= 1 || length > MAX_PATH * 4)
		return false;

	out.resize(static_cast<size_t>(length) - 1);

	return WideCharToMultiByte(CP_ACP, 0, wide, -1, &out[0], length, nullptr, nullptr) == length;
}

std::wstring Widen(const std::string& narrow)
{
	const int length = MultiByteToWideChar(CP_ACP, 0, narrow.c_str(), -1, nullptr, 0);

	if (length <= 1)
		return std::wstring();

	std::wstring out(static_cast<size_t>(length) - 1, L'\0');
	MultiByteToWideChar(CP_ACP, 0, narrow.c_str(), -1, &out[0], length);

	return out;
}

HANDLE WINAPI HookedCreateFileW(LPCWSTR fileName, DWORD access, DWORD share,
	LPSECURITY_ATTRIBUTES security, DWORD creation, DWORD flags, HANDLE templateFile)
{
	std::string asked;
	std::string replacement;

	if ((access & GENERIC_WRITE) == 0 && Narrow(fileName, asked) &&
		Redirect(asked.c_str(), replacement))
	{
		return g_createFileWHook.Original()(Widen(replacement).c_str(), access, share, security, creation, flags,
			templateFile);
	}

	return g_createFileWHook.Original()(fileName, access, share, security, creation, flags, templateFile);
}

DWORD WINAPI HookedGetFileAttributesW(LPCWSTR fileName)
{
	std::string asked;
	std::string replacement;

	if (Narrow(fileName, asked) && Redirect(asked.c_str(), replacement))
		return g_getFileAttributesWHook.Original()(Widen(replacement).c_str());

	return g_getFileAttributesWHook.Original()(fileName);
}

void IndexUserMusic(FileIndex& into)
{
	for (const UserMusic::Entry& entry : UserMusic::Snapshot())
	{
		if (entry.status != UserMusic::Status_Ready)
			continue;

		into.Add(FileIndex::Key("Bgm\\" + entry.slotName + ".ogg"), entry.playPath);
	}
}

void IndexSoundPacks(FileIndex& into)
{
	for (const SoundPacks::Entry& entry : SoundPacks::Snapshot())
		into.Add(entry.key, entry.path);
}

bool AnyLocalised(const FileIndex& index)
{
	for (const auto& entry : index.Entries())
	{
		if (entry.first.compare(0, 3, "___") == 0)
			return true;
	}

	return false;
}

void ArmSearchPath()
{
	if (!DataSearchPath::IsSupported())
	{
		LOG("ModFiles: this build has no data search path, so only the files the game opens by "
			"name can be replaced");
		return;
	}

	if (DataSearchPath::PointOverrides(GetModRootPath(kProbeFolder)))
		return;

	LOG("ModFiles: no search path slot was free, so only the files the game opens by name can be "
		"replaced");
}

bool Bookkeeping(const std::string& key)
{
	return EndsWithNoCase(key, kStageSettingsLeaf);
}

uint64_t Fingerprint(const FileIndex& index)
{
	uint64_t sum = 0;

	for (const FileIndex::Stamps::value_type& stamp : index.Stamped())
	{
		if (Bookkeeping(stamp.first))
			continue;

		uint64_t hash = 0xcbf29ce484222325ull;

		for (const char letter : stamp.first)
			hash = (hash ^ static_cast<uint8_t>(letter)) * 0x100000001b3ull;

		sum += (hash ^ stamp.second) * 0x9e3779b97f4a7c15ull;
	}

	return sum;
}

bool Rebuild()
{
	FileIndex user;
	user.Walk(g_root);

	const uint64_t fingerprint = Fingerprint(user);
	const bool changed = fingerprint != g_fingerprint;
	g_fingerprint = fingerprint;

	FileIndex built;

	if (!Features::IsStreamerModeFrozen())
	{
		if (Features::IsLoaded(FeatureCatalog::Id_ModPacks))
			ModPacks::Layer(built);

		if (Features::IsLoaded(FeatureCatalog::Id_CharacterArt))
			PortraitLayer::Layer(built);

		const bool stagesOn = Features::IsLoaded(FeatureCatalog::Id_Stages);

		for (const FileIndex::Map::value_type& entry : user.Entries())
		{
			if (ModFileFilter::Keeps(entry.first, stagesOn))
				built.Add(entry.first, entry.second);
		}

		if (stagesOn)
			BgListOverride::Layer(built);

		if (Features::IsLoaded(FeatureCatalog::Id_ModPacks))
		{
			BgmOverride::Layer(built);
			CharaRoster::Layer(built);
		}

		if (Features::IsLoaded(FeatureCatalog::Id_Music))
			BgmPicker::Layer(built);
		Missions::Layer(built);

		InterlockedExchange(&g_userFileCount, user.Count());

		if (Features::IsLoaded(FeatureCatalog::Id_Music))
			IndexUserMusic(built);
		if (Features::IsLoaded(FeatureCatalog::Id_VoicesAndSound))
			IndexSoundPacks(built);
	}
	else
	{
		InterlockedExchange(&g_userFileCount, 0);
	}

	const bool localised = AnyLocalised(built);

	sprintf_s(g_status, DataSearchPath::OverridesArmed()
		? "%d file(s) are read before the game's archive"
		: "%d file(s) override the game", built.Count());

	AcquireSRWLockExclusive(&g_filesLock);
	g_files.Swap(built);
	g_hasLanguageEntries = localised;
	const int count = g_files.Count();
	ReleaseSRWLockExclusive(&g_filesLock);

	InterlockedExchange(&g_indexed, count);

	DataSearchPath::HoldOverrides(count > 0);

	const bool wantHooks = count > 0 || Features::IsLoaded(FeatureCatalog::Id_GamePatches);
	g_createFileAHook.SetEnabled(wantHooks);
	g_getFileAttributesAHook.SetEnabled(wantHooks);
	g_createFileWHook.SetEnabled(wantHooks);
	g_getFileAttributesWHook.SetEnabled(wantHooks);

	return changed;
}

void WatchFolder(int which, const std::string& folder)
{
	g_watch[which] = FindFirstChangeNotificationA(folder.c_str(), TRUE,
		FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE |
		FILE_NOTIFY_CHANGE_LAST_WRITE);

	if (g_watch[which] != INVALID_HANDLE_VALUE)
		return;

	LOG("ModFiles: %s cannot be watched, so a file dropped in it needs a rescan", folder.c_str());
}

void RebuildAndCount(bool packsChanged)
{
	if (!Rebuild() && !packsChanged)
	{
		LOG("ModFiles: only the mod's bookkeeping changed, %s", g_status);
		return;
	}

	InterlockedIncrement(&g_revision);
	LOG("ModFiles: %s", g_status);
}

bool Stirred()
{
	bool stirred = false;

	for (int i = 0; i < 3; ++i)
	{
		if (g_watch[i] == INVALID_HANDLE_VALUE ||
			WaitForSingleObject(g_watch[i], 0) != WAIT_OBJECT_0)
		{
			continue;
		}

		FindNextChangeNotification(g_watch[i]);
		g_packsStirred = g_packsStirred || i >= 1;
		stirred = true;
	}

	if (!stirred)
		return false;

	g_stirredAt = GetTickCount();
	g_stirred = true;

	return true;
}

}

bool ModFiles::Initialize()
{
	g_root = GetModRootPath("Mods");
	g_gameRoot = FileIndex::Key(GetModDirectory().c_str(), GetModDirectory().size());

	if (!g_gameRoot.empty() && g_gameRoot.back() != '\\')
		g_gameRoot.push_back('\\');

	g_probeRoot = FileIndex::Key(GetModRootPath(kProbeFolder));

	if (!g_probeRoot.empty() && g_probeRoot.compare(0, g_gameRoot.size(), g_gameRoot) == 0)
		g_probeRoot.erase(0, g_gameRoot.size());

	if (!g_probeRoot.empty() && g_probeRoot.back() != '\\')
		g_probeRoot.push_back('\\');

	if (GetFileAttributesA(g_root.c_str()) == INVALID_FILE_ATTRIBUTES)
		CreateDirectoryA(g_root.c_str(), nullptr);

	DataSearchPath::LogSlots("as the game left them");
	ArmSearchPath();

	ModPacks::Scan();

	WatchFolder(0, g_root);
	WatchFolder(1, ModPacks::Root());

	std::string gameMods = GetModDirectory();
	while (!gameMods.empty() && (gameMods.back() == '\\' || gameMods.back() == '/'))
		gameMods.pop_back();
	gameMods += "\\mods";
	if (GetFileAttributesA(gameMods.c_str()) != INVALID_FILE_ATTRIBUTES)
		WatchFolder(2, gameMods);

	UserMusic::Scan();
	SoundPacks::Scan();
	Rebuild();

	const bool create = g_createFileAHook.InstallApi("kernel32.dll", "CreateFileA", &HookedCreateFileA);

	const bool attributes = g_getFileAttributesAHook.InstallApi("kernel32.dll", "GetFileAttributesA", &HookedGetFileAttributesA);

	const bool createWide = g_createFileWHook.InstallApi("kernel32.dll", "CreateFileW", &HookedCreateFileW);

	const bool attributesWide = g_getFileAttributesWHook.InstallApi("kernel32.dll", "GetFileAttributesW", &HookedGetFileAttributesW);

	if (!createWide || !attributesWide)
		LOG("ModFiles: the wide file hooks could not be installed, ANSI only");

	if (!create || !attributes)
	{
		AcquireSRWLockExclusive(&g_filesLock);
		g_files.Clear();
		ReleaseSRWLockExclusive(&g_filesLock);

		InterlockedExchange(&g_indexed, 0);
		DataSearchPath::HoldOverrides(false);

		strncpy_s(g_status, "the file hooks could not be installed", _TRUNCATE);
		LOG("ModFiles: %s", g_status);
		return false;
	}

	HookManager::EnableAllHooks();

	if (InterlockedCompareExchange(&g_indexed, 0, 0) == 0 && !Features::IsLoaded(FeatureCatalog::Id_GamePatches))
	{
		g_createFileAHook.SetEnabled(false);
		g_getFileAttributesAHook.SetEnabled(false);
		g_createFileWHook.SetEnabled(false);
		g_getFileAttributesWHook.SetEnabled(false);
	}

	LOG("ModFiles: %s, from %s", g_status, g_root.c_str());
	return true;
}

void ModFiles::Rescan()
{
	g_stirred = false;

	if (g_packsStirred)
	{
		g_packsStirred = false;
		ModPacks::RequestScan();
	}

	RebuildAndCount(false);
}

long ModFiles::Revision()
{
	return InterlockedCompareExchange(&g_revision, 0, 0);
}

void ModFiles::OnFrame()
{
	if (!g_slotsLogged)
	{
		g_slotsLogged = true;
		DataSearchPath::LogSlots("once the game had booted");
	}

	if (InterlockedCompareExchange(&g_loadStage, -1, -1) >= 0
		&& GetTickCount() - g_loadLast > kLoadQuietMs)
	{
		CloseLoad();
	}

	if (ModPacks::AdoptScan())
		RebuildAndCount(true);

	if (Stirred())
		return;

	if (!g_stirred || GetTickCount() - g_stirredAt < kSettleMs)
		return;

	g_stirred = false;
	LOG("ModFiles: the Mods folder changed");
	Rescan();
}

int ModFiles::UserFileCount()
{
	return static_cast<int>(g_userFileCount);
}

int ModFiles::Count()
{
	AcquireSRWLockShared(&g_filesLock);
	const int count = g_files.Count();
	ReleaseSRWLockShared(&g_filesLock);
	return count;
}

int ModFiles::Hits()
{
	return static_cast<int>(g_hits);
}

bool ModFiles::Find(const char* gamePath, std::string& out)
{
	const std::string key = Normalise(gamePath);

	if (key.empty())
		return false;

	AcquireSRWLockShared(&g_filesLock);
	const std::string* const found = g_files.Find(key);

	if (found != nullptr)
		out = *found;

	ReleaseSRWLockShared(&g_filesLock);
	return found != nullptr;
}

const char* ModFiles::Root()
{
	return g_root.c_str();
}

const char* ModFiles::LoadText()
{
	return g_loadStatus;
}

const char* ModFiles::StatusText()
{
	return g_status;
}
