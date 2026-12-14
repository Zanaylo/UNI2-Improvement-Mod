#include "Palette/PaletteRemoval.h"

#include "Core/FileSystem.h"
#include "Core/logger.h"
#include "Palette/ColourSlotMemory.h"
#include "Palette/ColourSlots.h"
#include "Palette/PaletteChoice.h"
#include "Palette/PaletteFile.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteManager.h"

#include <Windows.h>

#include <cstring>

namespace {

bool Exists(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

}

bool PaletteRemoval::Remove(int chara, const std::string& file)
{
	const std::string path = PaletteLibrary::PathOf(chara, file.c_str());

	if (!Exists(path) || !MoveToRecycleBin(path))
	{
		LOG("palette library: '%s' of %s could not be moved to the Recycle Bin", file.c_str(),
			PaletteManager::GetCharaName(chara));
		return false;
	}

	const std::string companion = PaletteLibrary::PathOf(chara, PaletteFile::CompanionOf(file).c_str());

	if (Exists(companion))
		MoveToRecycleBin(companion);

	ColourSlots::Release(chara, file.c_str());

	if (_stricmp(PaletteChoice::Remembered(chara), file.c_str()) == 0)
		PaletteChoice::Forget(chara);

	for (int side = 0; side < ColourSlotMemory::kSides; ++side)
	{
		if (_stricmp(ColourSlotMemory::Recall(side, chara), file.c_str()) == 0)
			ColourSlotMemory::Remember(side, chara, "");
	}

	PaletteLibrary::Rescan(chara);

	LOG("palette library: moved '%s' of %s to the Recycle Bin", file.c_str(), PaletteManager::GetCharaName(chara));
	return true;
}
