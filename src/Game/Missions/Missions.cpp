#include "Game/Missions/Missions.h"

#include "Core/FileIndex.h"
#include "Core/FileSystem.h"
#include "Core/Formats/TextEncoding.h"
#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Files/DataArchive.h"
#include "Game/Files/GameLanguage.h"
#include "Game/Files/ModFiles.h"
#include "Game/Missions/MissionHooks.h"
#include "Game/Missions/MissionProgress.h"
#include "Game/Missions/MissionScript.h"
#include "Game/Missions/MissionSlots.h"
#include "Game/Missions/SkillWords.h"

#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <utility>

namespace {

constexpr const char* kTutorialFolder = "grpdat\\tutorial";
constexpr const char* kDefineFile = "_define.txt";
constexpr const char* kInfoFile = "_info.txt";
constexpr const char* kUserDefine = "Mods\\grpdat\\tutorial\\_define.txt";
constexpr const char* kUserInfo = "Mods\\grpdat\\tutorial\\chr%03d\\_info.txt";
constexpr const char* kCharacterFolder = "grpdat\\tutorial\\chr%03d";
constexpr const char* kInfoKey = "grpdat\\tutorial\\chr%03d\\_info.txt";
constexpr const char* kDemoKey = "grpdat\\tutorial\\chr%03d\\%smvp.dat";
constexpr const char* kGeneratedFolder = "Generated\\Missions";
constexpr const char* kGeneratedInfo = "Generated\\Missions\\chr%03d_info.txt";
constexpr const char* kProgressFile = "MissionProgress.txt";
constexpr const char* kMenuTitle = "Add-on missions";
constexpr const char* kMenuExplanation = "Missions added by your add-ons.";
constexpr size_t kPathBytes = 96;

SRWLOCK g_lock = SRWLOCK_INIT;
MissionCatalog g_catalog;
MissionProgress g_progress;
SkillWords g_words;
MissionSlots g_served;
bool g_loaded = false;
std::atomic<bool> g_dirty{ false };
char g_status[192] = "no add-on missions";

std::string Formatted(const char* pattern, int character, const char* text = "")
{
	char out[kPathBytes] = {};
	sprintf_s(out, pattern, character, text);
	return out;
}

std::string AsText(const std::vector<uint8_t>& bytes)
{
	return std::string(bytes.begin(), bytes.end());
}

std::string ReadGameText(const std::string& userPath, const char* folder, const char* file)
{
	std::vector<uint8_t> bytes;

	if (ReadWholeFile(GetModRootPath(userPath), bytes))
		return AsText(bytes);

	DataArchive::Read(folder, file, bytes);
	return AsText(bytes);
}

std::string ProgressPath()
{
	return GetModRootPath(kProgressFile);
}

void LoadOnce()
{
	if (g_loaded)
		return;

	g_loaded = true;

	const int words = g_words.Load(ReadGameText(kUserDefine, kTutorialFolder, kDefineFile));

	std::vector<uint8_t> progress;
	ReadWholeFile(ProgressPath(), progress);
	g_progress.Parse(AsText(progress));

	LOG("Missions: %d recipe word(s) in the game's mission definitions", words);
}

void SaveProgress(const std::string& text)
{
	if (!WriteWholeFile(ProgressPath(), std::vector<uint8_t>(text.begin(), text.end())))
		LOG("Missions: the mission progress could not be written to %s", ProgressPath().c_str());
}

bool FileExists(const std::string& path)
{
	const DWORD attributes = GetFileAttributesA(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool Reject(std::string& outError, const std::string& why)
{
	outError = why;
	return false;
}

std::string ForGame(const std::string& utf8, unsigned int codePage)
{
	std::string encoded;
	return TextEncoding::Utf8ToCodePage(utf8, codePage, encoded) ? encoded : utf8;
}

std::string MenuText(const char* english, unsigned int codePage)
{
	std::string encoded;
	bool lossy = false;

	if (TextEncoding::Utf8ToCodePage(Tr(english), codePage, encoded, &lossy) && !lossy)
		return encoded;

	return english;
}

struct CharacterMissions
{
	int character = 0;
	std::vector<MissionSpec> missions;
	std::vector<MissionCatalog::Category> categories;
};

std::vector<CharacterMissions> Snapshot()
{
	std::vector<CharacterMissions> out;

	AcquireSRWLockShared(&g_lock);

	for (const int character : g_catalog.Characters())
	{
		CharacterMissions served;
		served.character = character;
		served.categories = g_catalog.Categories(character);

		for (const MissionSpec* mission : g_catalog.Of(character))
			served.missions.push_back(*mission);

		out.push_back(std::move(served));
	}

	ReleaseSRWLockShared(&g_lock);
	return out;
}

int MenuIndex(const std::vector<MissionCatalog::Category>& categories, const std::string& name)
{
	for (size_t i = 0; i < categories.size(); ++i)
	{
		if (categories[i].name == name)
			return static_cast<int>(i);
	}

	return 0;
}

std::vector<MissionScript::Menu> MenusFor(const std::vector<MissionCatalog::Category>& categories,
	unsigned int codePage)
{
	std::vector<MissionScript::Menu> menus;

	for (const MissionCatalog::Category& category : categories)
	{
		MissionScript::Menu menu;
		menu.title = category.name.empty() ? MenuText(kMenuTitle, codePage) : ForGame(category.name, codePage);
		menu.explanation = category.explanation.empty()
			? MenuText(kMenuExplanation, codePage)
			: ForGame(category.explanation, codePage);
		menus.push_back(std::move(menu));
	}

	return menus;
}

MissionScript::Entry EntryFor(const MissionSpec& spec, int slot, int menu, unsigned int codePage)
{
	MissionScript::Entry entry;
	entry.title = ForGame(spec.title, codePage);
	entry.explanation = ForGame(spec.explanation, codePage);
	entry.stringId = MissionCatalog::StringId(slot, spec.id);
	entry.position = MissionCatalog::PositionWord(spec.position);
	entry.dummy = MissionCatalog::DummyWord(spec.dummy);
	entry.gauge = MissionCatalog::GaugeWord(spec.gauge);
	entry.slot = slot;
	entry.menu = menu;
	entry.recipe = spec.recipe;
	entry.overrides = spec.overrides;
	return entry;
}

bool ServeCharacter(const CharacterMissions& source, unsigned int codePage, FileIndex& into, MissionSlots& served)
{
	const int character = source.character;
	const std::vector<MissionSpec>& missions = source.missions;
	const std::string folder = Formatted(kCharacterFolder, character);
	const std::string base = ReadGameText(Formatted(kUserInfo, character), folder.c_str(), kInfoFile);

	std::vector<MissionScript::Entry> entries;

	for (size_t i = 0; i < missions.size(); ++i)
	{
		entries.push_back(EntryFor(missions[i], MissionCatalog::kFirstSlot + static_cast<int>(i),
			MenuIndex(source.categories, missions[i].category), codePage));
	}

	std::string composed;

	if (base.empty() || !MissionScript::Compose(base, entries, MenusFor(source.categories, codePage), composed))
	{
		LOG("Missions: character %d has no mission list this add-on mission can join", character);
		return false;
	}

	const std::string path = GetModRootPath(Formatted(kGeneratedInfo, character));

	if (!WriteWholeFile(path, std::vector<uint8_t>(composed.begin(), composed.end())))
	{
		LOG("Missions: %s could not be written", path.c_str());
		return false;
	}

	into.Add(FileIndex::Key(Formatted(kInfoKey, character)), path);

	for (size_t i = 0; i < missions.size(); ++i)
	{
		const int slot = entries[i].slot;
		into.Add(FileIndex::Key(Formatted(kDemoKey, character, entries[i].stringId.c_str())), missions[i].demo);
		served.Assign(character, slot, missions[i].addon, missions[i].id);
	}

	return true;
}

}

bool Missions::Add(const MissionSpec& spec, std::string& outError)
{
	if (!FileExists(spec.demo))
		return Reject(outError, "the demo file was not found: " + spec.demo);

	if (!MissionHooks::Install())
		return Reject(outError, "this game version's mission progress could not be hooked");

	AcquireSRWLockExclusive(&g_lock);
	LoadOnce();

	const bool added = g_words.Count() > 0
		? g_catalog.Add(spec, g_words, outError)
		: Reject(outError, "the game's mission definitions could not be read");

	ReleaseSRWLockExclusive(&g_lock);

	if (added)
		g_dirty = true;

	return added;
}

bool Missions::Remove(const std::string& addon, const std::string& id)
{
	AcquireSRWLockExclusive(&g_lock);
	const bool removed = g_catalog.Remove(addon, id);
	ReleaseSRWLockExclusive(&g_lock);

	if (removed)
		g_dirty = true;

	return removed;
}

int Missions::RemoveAddon(const std::string& addon)
{
	AcquireSRWLockExclusive(&g_lock);
	const int removed = g_catalog.RemoveAddon(addon);
	ReleaseSRWLockExclusive(&g_lock);

	if (removed > 0)
		g_dirty = true;

	return removed;
}

void Missions::Clear()
{
	AcquireSRWLockExclusive(&g_lock);
	const bool had = g_catalog.Count() > 0;
	g_catalog = MissionCatalog();
	ReleaseSRWLockExclusive(&g_lock);

	if (had)
		g_dirty = true;
}

uint8_t Missions::Cleared(const std::string& addon, const std::string& id)
{
	AcquireSRWLockShared(&g_lock);
	const uint8_t value = g_progress.Get(addon, id);
	ReleaseSRWLockShared(&g_lock);

	return value;
}

std::vector<MissionSpec> Missions::Of(const std::string& addon)
{
	std::vector<MissionSpec> out;

	AcquireSRWLockShared(&g_lock);

	for (const int character : g_catalog.Characters())
	{
		for (const MissionSpec* mission : g_catalog.Of(character))
		{
			if (mission->addon == addon)
				out.push_back(*mission);
		}
	}

	ReleaseSRWLockShared(&g_lock);
	return out;
}

bool Missions::ClearedAt(int character, int slot, uint8_t& outValue)
{
	AcquireSRWLockShared(&g_lock);
	const MissionSlots::Owner* const owner = g_served.Find(character, slot);
	const bool known = owner != nullptr;
	outValue = known ? g_progress.Get(owner->addon, owner->id) : 0;
	ReleaseSRWLockShared(&g_lock);

	return known;
}

bool Missions::OverlayCleared(int character, uint8_t* block, size_t blockBytes)
{
	AcquireSRWLockShared(&g_lock);
	const bool served = g_served.Serves(character);

	if (served)
		g_served.Overlay(character, g_progress, block, blockBytes);

	ReleaseSRWLockShared(&g_lock);
	return served;
}

bool Missions::StoreAt(int character, int slot, uint8_t value)
{
	AcquireSRWLockExclusive(&g_lock);
	const MissionSlots::Owner* const owner = g_served.Find(character, slot);
	const bool changed = owner != nullptr && g_progress.Set(owner->addon, owner->id, value);
	const std::string text = changed ? g_progress.Compose() : std::string();
	ReleaseSRWLockExclusive(&g_lock);

	if (changed)
		SaveProgress(text);

	return changed;
}

void Missions::Layer(FileIndex& into)
{
	const std::vector<CharacterMissions> characters = Snapshot();
	const unsigned int codePage = GameLanguage::CodePage();

	if (!characters.empty())
		CreateDirectoryA(GetModRootPath(kGeneratedFolder).c_str(), nullptr);

	MissionSlots served;
	int servedCharacters = 0;

	for (const CharacterMissions& character : characters)
		servedCharacters += ServeCharacter(character, codePage, into, served) ? 1 : 0;

	const int servedMissions = served.Count();

	AcquireSRWLockExclusive(&g_lock);
	g_served = std::move(served);
	ReleaseSRWLockExclusive(&g_lock);

	sprintf_s(g_status, "%d add-on mission(s) for %d character(s)", servedMissions, servedCharacters);

	if (!characters.empty())
		LOG("Missions: %s, game text in code page %u", g_status, codePage);
}

void Missions::OnFrame()
{
	if (!g_dirty.load(std::memory_order_relaxed) || !g_dirty.exchange(false))
		return;

	ModFiles::Rescan();
}

const char* Missions::StatusText()
{
	return g_status;
}
