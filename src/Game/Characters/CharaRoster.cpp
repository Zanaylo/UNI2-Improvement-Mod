#include "Game/Characters/CharaRoster.h"

#include "Core/FileIndex.h"
#include "Core/Formats/TextEncoding.h"
#include "Core/TextFile.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Characters/AddedCharacters.h"
#include "Game/Characters/CharaSlots.h"
#include "Game/Characters/RosterText.h"
#include "Game/Characters/ScriptCapacity.h"
#include "Game/Files/DataArchive.h"
#include "Game/Files/GameLanguage.h"
#include "Game/Files/ModPacks.h"

#include <Windows.h>

#include <algorithm>
#include <map>
#include <mutex>

namespace {

using RosterDeclarations::Character;
using RosterDeclarations::Refusal;
using RosterDeclarations::Refused;

struct GameFile
{
	const char* folder;
	const char* file;
};

constexpr GameFile kCharaTable = { "System", "BtlCharaTbl.txt" };
constexpr GameFile kSelectIcons = { "grpdat\\CSel", "CSelAnim.ini" };
constexpr GameFile kNames = { "System", "BtlCharaTbl_str.ini" };
constexpr GameFile kScripts[] = {
	{ "script", "Battle_Std.txt" },
	{ "script", "btl_StdMoveTbl.txt" },
};

constexpr const char* kDescription = "mod.ini";
constexpr const char* kGeneratedFolder = "Generated\\Roster";
constexpr const char* kLanguagePrefix = "___";
constexpr unsigned int kShiftJisCodePage = 932;

struct Remembered
{
	std::string packPath;
	std::string packName;
	CharaRoster::PackCharacters characters;
};

SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<Remembered> g_packs;
std::map<int, std::string> g_names;

std::mutex g_archiveLock;
std::map<std::string, std::string> g_archiveTexts;

std::string Path(const GameFile& file)
{
	return std::string(file.folder) + "\\" + file.file;
}

std::string KeyOf(const GameFile& file)
{
	return FileIndex::Key(Path(file));
}

std::string ArchiveText(const std::string& folder, const char* file)
{
	std::lock_guard<std::mutex> guard(g_archiveLock);

	const std::string cacheKey = FileIndex::Key(folder + "\\" + file);
	const auto cached = g_archiveTexts.find(cacheKey);

	if (cached != g_archiveTexts.end())
		return cached->second;

	std::vector<uint8_t> bytes;
	DataArchive::Read(folder.c_str(), file, bytes);

	return g_archiveTexts[cacheKey] = std::string(bytes.begin(), bytes.end());
}

std::string ServedText(const FileIndex& into, const std::string& key)
{
	const std::string* const path = into.Find(key);
	return path == nullptr ? std::string() : TextFile::ReadAll(*path);
}

std::string LanguageFolder(const char* folder)
{
	const std::string language = GameLanguage::Name();
	return language.empty() ? std::string() : kLanguagePrefix + language + "\\" + folder;
}

std::string Base(const FileIndex& into, const GameFile& file, bool localised)
{
	const std::string languageFolder = localised ? LanguageFolder(file.folder) : std::string();

	if (!languageFolder.empty())
	{
		const std::string text = ServedText(into, FileIndex::Key(languageFolder + "\\" + file.file));

		if (!text.empty())
			return text;
	}

	const std::string served = ServedText(into, KeyOf(file));

	if (!served.empty())
		return served;

	if (!languageFolder.empty())
	{
		const std::string text = ArchiveText(languageFolder, file.file);

		if (!text.empty())
			return text;
	}

	return ArchiveText(file.folder, file.file);
}

void RemoveLocalisedCopies(FileIndex& into, const std::string& key)
{
	const std::string suffix = "\\" + key;
	std::vector<std::string> shadowed;

	for (const FileIndex::Map::value_type& entry : into.Entries())
	{
		if (entry.first.compare(0, 3, kLanguagePrefix) == 0 && EndsWithNoCase(entry.first, suffix.c_str()))
			shadowed.push_back(entry.first);
	}

	for (const std::string& one : shadowed)
		into.Remove(one);
}

void Serve(FileIndex& into, const GameFile& file, const std::string& text)
{
	const std::string path = GetModRootPath(std::string(kGeneratedFolder) + "\\" + file.file);

	if (TextFile::ReadAll(path) != text)
	{
		CreateDirectoryTree(GetModRootPath(kGeneratedFolder));

		if (!TextFile::WriteReplacing(path, text))
		{
			LOG("CharaRoster: %s could not be written, the game reads its own copy", path.c_str());
			return;
		}

		LOG("CharaRoster: %s is composed (%d bytes)", Path(file).c_str(), static_cast<int>(text.size()));
	}

	const std::string key = KeyOf(file);
	RemoveLocalisedCopies(into, key);
	into.Add(key, path);
}

std::vector<Character> Declared(const ModPacks::Pack& pack)
{
	const std::string text = TextFile::ReadAll(pack.path + "\\" + kDescription);
	return text.empty() ? std::vector<Character>() : RosterDeclarations::Parse(text);
}

std::string Encoded(const std::string& utf8, unsigned int codePage)
{
	std::string out;
	return TextEncoding::Utf8ToCodePage(utf8, codePage, out) ? out : utf8;
}

RosterText::Characters WithNames(const RosterText::Characters& characters, unsigned int codePage)
{
	RosterText::Characters encoded = characters;

	for (Character& character : encoded)
		character.name = Encoded(character.name, codePage);

	return encoded;
}

const char* RefusalText(Refusal why)
{
	switch (why)
	{
	case Refusal::OutOfRange:
		return "is past the game's last character slot";
	case Refusal::OwnedByGame:
		return "belongs to one of the game's own characters";
	case Refusal::TakenHigher:
		return "is already used by a pack higher in the list";
	}

	return "";
}

void LogRefusals(const RosterDeclarations::Claims& claims, const std::vector<ModPacks::Pack>& packs)
{
	for (const Refused& refused : claims.refused)
	{
		LOG("CharaRoster: %s in %s is left out, the number %s", CharaSlots::FolderName(refused.number).c_str(),
			packs[static_cast<size_t>(refused.pack)].manifest.name.c_str(), RefusalText(refused.why));
	}
}

void Remember(const RosterDeclarations::Claims& claims, const std::vector<ModPacks::Pack>& packs)
{
	std::vector<Remembered> remembered;
	std::map<int, std::string> names;

	for (const ModPacks::Pack& pack : packs)
		remembered.push_back({ pack.path, pack.manifest.name, {} });

	for (const RosterDeclarations::Claimed& claimed : claims.claimed)
	{
		remembered[static_cast<size_t>(claimed.pack)].characters.added.push_back(claimed.character.number);
		names[claimed.character.number] = claimed.character.name;
	}

	for (const Refused& refused : claims.refused)
		remembered[static_cast<size_t>(refused.pack)].characters.refused.push_back(refused);

	AcquireSRWLockExclusive(&g_lock);
	g_packs.swap(remembered);
	g_names.swap(names);
	ReleaseSRWLockExclusive(&g_lock);
}

int HighestNumber(const std::vector<int>& numbers)
{
	return numbers.empty() ? -1 : *std::max_element(numbers.begin(), numbers.end());
}

void RaiseScriptCapacity(FileIndex& into, int needed)
{
	for (const GameFile& script : kScripts)
	{
		const std::string base = Base(into, script, false);
		const int capacity = ScriptCapacity::Capacity(base);

		if (capacity == ScriptCapacity::kNone || capacity >= needed)
			continue;

		LOG("CharaRoster: %s holds %d characters and the roster needs %d, so it is raised to %d",
			Path(script).c_str(), capacity, needed, CharaSlots::Count());

		Serve(into, script, ScriptCapacity::Raise(base, CharaSlots::Count()));
	}
}

}

void CharaRoster::Layer(FileIndex& into)
{
	const std::vector<ModPacks::Pack> packs = ModPacks::EnabledTopDown();
	std::vector<std::vector<Character>> declared;
	bool anyDeclared = false;

	for (const ModPacks::Pack& pack : packs)
	{
		declared.push_back(Declared(pack));
		anyDeclared = anyDeclared || !declared.back().empty();
	}

	if (!anyDeclared && !into.Has(KeyOf(kCharaTable)))
	{
		AddedCharacters::Clear();
		Remember({}, packs);
		return;
	}

	const std::string baseTable = Base(into, kCharaTable, false);

	if (baseTable.empty())
	{
		LOG("CharaRoster: the game's character table could not be read, so no character is added");
		Remember({}, packs);
		return;
	}

	const RosterDeclarations::Claims claims = RosterDeclarations::Claim(declared, RosterText::DefinedNumbers(baseTable));
	LogRefusals(claims, packs);
	Remember(claims, packs);

	RosterText::Characters added;

	for (const RosterDeclarations::Claimed& claimed : claims.claimed)
		added.push_back(claimed.character);

	const std::string table = RosterText::ComposeCharaTable(baseTable, WithNames(added, kShiftJisCodePage));

	if (!added.empty())
	{
		Serve(into, kCharaTable, table);

		const std::string icons = Base(into, kSelectIcons, false);
		const std::string names = Base(into, kNames, true);

		if (!icons.empty())
			Serve(into, kSelectIcons, RosterText::ComposeSelectIcons(icons, table, added));

		if (!names.empty())
			Serve(into, kNames, RosterText::ComposeNames(names, WithNames(added, GameLanguage::CodePage())));

		LOG("CharaRoster: %d character(s) added to the roster", static_cast<int>(added.size()));
	}

	const std::vector<int> defined = RosterText::DefinedNumbers(table);
	const std::vector<int> shipped = RosterText::DefinedNumbers(ArchiveText(kCharaTable.folder, kCharaTable.file));

	AddedCharacters::Learn(into, shipped, defined);
	RaiseScriptCapacity(into, HighestNumber(defined) + 1);
}

bool CharaRoster::Report(const std::string& packPath, PackCharacters& out)
{
	out = PackCharacters();

	AcquireSRWLockShared(&g_lock);

	for (const Remembered& pack : g_packs)
	{
		if (pack.packPath == packPath)
			out = pack.characters;
	}

	ReleaseSRWLockShared(&g_lock);

	return !out.added.empty() || !out.refused.empty();
}

std::string CharaRoster::Name(int number)
{
	AcquireSRWLockShared(&g_lock);
	const auto found = g_names.find(number);
	const std::string name = found == g_names.end() ? std::string() : found->second;
	ReleaseSRWLockShared(&g_lock);

	return name;
}

std::string CharaRoster::PackName(int packIndex)
{
	AcquireSRWLockShared(&g_lock);
	const std::string name = packIndex >= 0 && static_cast<size_t>(packIndex) < g_packs.size()
		? g_packs[static_cast<size_t>(packIndex)].packName
		: std::string();
	ReleaseSRWLockShared(&g_lock);

	return name;
}
