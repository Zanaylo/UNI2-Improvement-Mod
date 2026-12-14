#include "Palette/ColourSlotMemory.h"

#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Palette/ColourSlots.h"
#include "Palette/PaletteManager.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

constexpr const char* kSection = "PaletteSlots";
constexpr int kFileLength = 128;

char g_files[ColourSlotMemory::kSides][ColourSlots::kCharacters][kFileLength] = {};
bool g_loaded[ColourSlotMemory::kSides][ColourSlots::kCharacters] = {};

bool IsValid(int side, int chara)
{
	return side >= 0 && side < ColourSlotMemory::kSides &&
		chara >= 0 && chara < ColourSlots::kCharacters;
}

void KeyFor(int side, int chara, char* key, size_t size)
{
	sprintf_s(key, size, "LastP%d.%s", side + 1, PaletteManager::GetCharaName(chara));
}

void EnsureLoaded(int side, int chara)
{
	if (g_loaded[side][chara])
		return;

	g_loaded[side][chara] = true;
	g_files[side][chara][0] = '\0';

	const std::string path = Settings::GetIniPath();

	if (path.empty())
		return;

	char key[64] = {};
	KeyFor(side, chara, key, sizeof(key));
	Ini::GetString(kSection, key, "", g_files[side][chara], kFileLength, path.c_str());
}

}

void ColourSlotMemory::Remember(int side, int chara, const char* file)
{
	if (!IsValid(side, chara))
		return;

	const char* const value = file != nullptr ? file : "";
	strncpy_s(g_files[side][chara], kFileLength, value, _TRUNCATE);
	g_loaded[side][chara] = true;

	if (Settings::GetIniPath().empty())
		return;

	char key[64] = {};
	KeyFor(side, chara, key, sizeof(key));
	Settings::SaveString(kSection, key, value[0] != '\0' ? value : nullptr);
}

const char* ColourSlotMemory::Recall(int side, int chara)
{
	if (!IsValid(side, chara))
		return "";

	EnsureLoaded(side, chara);
	return g_files[side][chara];
}

void ColourSlotMemory::Reload()
{
	memset(g_loaded, 0, sizeof(g_loaded));
	memset(g_files, 0, sizeof(g_files));
}
