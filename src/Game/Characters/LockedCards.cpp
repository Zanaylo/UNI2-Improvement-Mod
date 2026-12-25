#include "Game/Characters/LockedCards.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Characters/LockedCardArt.h"
#include "Game/Files/DataArchive.h"
#include "Game/Files/GameLanguage.h"
#include "Game/Files/ModFiles.h"

#include <cstring>
#include <mutex>
#include <vector>

namespace {

constexpr const char* kLanguagePrefix = "___";
constexpr const char* kFolder = "grpdat\\CSel";
constexpr const char* kCacheFolder = "Cache\\CharacterSelect";

using Convert = bool (*)(const std::vector<uint8_t>& original, std::vector<uint8_t>& out);

bool Names(const std::vector<uint8_t>& original, std::vector<uint8_t>& out)
{
	const std::string text = LockedCardArt::WithLockedNames(std::string(original.begin(), original.end()));
	out.assign(text.begin(), text.end());
	return !out.empty();
}

struct Sheet
{
	const char* ending;
	const char* file;
	Convert convert;
	bool built;
	bool usable;
	std::string source;
	std::string path;
};

std::mutex g_lock;
Sheet g_sheets[] = {
	{ "\\grpdat\\csel\\csel00.pat", "csel00.pat", LockedCardArt::WithLockedCards, false, false, "", "" },
	{ "\\grpdat\\csel\\cselanim.ini", "CSelAnim.ini", Names, false, false, "", "" },
};

std::string Combine(const std::string& folder, const std::string& name)
{
	return folder + "\\" + name;
}

bool ReadOriginal(const Sheet& sheet, std::vector<uint8_t>& out)
{
	if (!sheet.source.empty())
		return ReadWholeFile(sheet.source, out);

	const std::string localised = Combine(kLanguagePrefix + GameLanguage::Name(), kFolder);

	return DataArchive::Read(localised.c_str(), sheet.file, out) ||
		DataArchive::Read(kFolder, sheet.file, out);
}

bool Build(Sheet& sheet)
{
	std::vector<uint8_t> original;
	std::vector<uint8_t> converted;

	if (!ReadOriginal(sheet, original) || !sheet.convert(original, converted))
		return false;

	const std::string folder = GetModRootPath(kCacheFolder);
	sheet.path = Combine(folder, sheet.file);

	return CreateDirectoryTree(folder) && WriteWholeFile(sheet.path, converted);
}

Sheet* SheetOf(const std::string& key)
{
	for (Sheet& sheet : g_sheets)
	{
		const size_t length = strlen(sheet.ending);

		if (key.size() >= length && key.compare(key.size() - length, length, sheet.ending) == 0)
			return &sheet;
	}

	return nullptr;
}

}

// The game only ships a padlocked card for the five characters added after launch; for the others it
// repeated another character's card or drew nothing.
bool LockedCards::Find(const std::string& key, std::string& out)
{
	Sheet* const sheet = SheetOf(key);

	if (sheet == nullptr)
		return false;

	std::string source;
	ModFiles::Find(Combine(kFolder, sheet->file).c_str(), source);

	std::lock_guard<std::mutex> guard(g_lock);

	if (!sheet->built || sheet->source != source)
	{
		sheet->built = true;
		sheet->source = source;
		sheet->usable = Build(*sheet);
		LOG("LockedCards: %s %s", sheet->file, sheet->usable ? "is ready" : "stays as the game has it");
	}

	if (!sheet->usable)
		return false;

	out = sheet->path;
	return true;
}
