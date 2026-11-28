#include "Game/Audio/SoundOwners.h"

#include "Game/Audio/AnnouncerImport.h"
#include "Game/Audio/AnnouncerRoster.h"
#include "Game/Tables/CharaTables.h"

#include <Windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

struct Announcer
{
	int owner;
	const char* name;
};

constexpr Announcer kAnnouncers[] = {
	{ 100, "Default announcer" },
	{ 101, "Silvaria announcer" },
	{ 102, "Tsukuyomi announcer" },
};

constexpr int kAnnouncerCount = sizeof(kAnnouncers) / sizeof(kAnnouncers[0]);

const Announcer* FindAnnouncer(int owner)
{
	for (const Announcer& announcer : kAnnouncers)
	{
		if (announcer.owner == owner)
			return &announcer;
	}

	return nullptr;
}

int MbtlIndexOf(int owner)
{
	for (int i = 0; i < AnnouncerRoster::Count(); ++i)
	{
		if (AnnouncerRoster::NumberOf(AnnouncerRoster::At(i).folder) == owner)
			return i;
	}

	return -1;
}

const std::vector<std::string>& MbtlNames()
{
	static std::vector<std::string> names;

	if (names.empty())
	{
		names.reserve(static_cast<size_t>(AnnouncerRoster::Count()));

		for (int i = 0; i < AnnouncerRoster::Count(); ++i)
			names.push_back(std::string(AnnouncerRoster::At(i).name) + " (MBTL)");
	}

	return names;
}

bool FolderExists(const std::string& path)
{
	const DWORD attr = GetFileAttributesA(path.c_str());
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

}

int SoundOwners::Count()
{
	return CharaTables::GetCharaCount() + kAnnouncerCount + AnnouncerRoster::Count();
}

int SoundOwners::At(int index)
{
	const int fighters = CharaTables::GetCharaCount();

	if (index < 0 || index >= Count())
		return -1;

	if (index < fighters)
		return index;

	if (index < fighters + kAnnouncerCount)
		return kAnnouncers[index - fighters].owner;

	const int mbtl = index - fighters - kAnnouncerCount;
	return AnnouncerRoster::NumberOf(AnnouncerRoster::At(mbtl).folder);
}

int SoundOwners::IndexOf(int owner)
{
	if (IsFighter(owner))
		return owner;

	const int fighters = CharaTables::GetCharaCount();

	for (int i = 0; i < kAnnouncerCount; ++i)
	{
		if (kAnnouncers[i].owner == owner)
			return fighters + i;
	}

	const int mbtl = MbtlIndexOf(owner);
	return mbtl >= 0 ? fighters + kAnnouncerCount + mbtl : -1;
}

bool SoundOwners::Has(int owner)
{
	return IndexOf(owner) >= 0;
}

bool SoundOwners::IsFighter(int owner)
{
	return owner >= 0 && owner < CharaTables::GetCharaCount();
}

bool SoundOwners::IsMbtlAnnouncer(int owner)
{
	return MbtlIndexOf(owner) >= 0;
}

bool SoundOwners::IsInstalled(int owner)
{
	if (!IsMbtlAnnouncer(owner))
		return Has(owner);

	char suffix[64] = {};
	sprintf_s(suffix, "\\se\\normal_se\\announce\\chr%03d", owner);

	const std::string root = AnnouncerImport::PackFolder();
	if (FolderExists(root + suffix))
		return true;

	sprintf_s(suffix, "\\se\\mainmenu_se\\chr%03d", owner);
	return FolderExists(root + suffix);
}

const char* SoundOwners::Name(int owner)
{
	if (const Announcer* const announcer = FindAnnouncer(owner))
		return announcer->name;

	const int mbtl = MbtlIndexOf(owner);
	if (mbtl >= 0)
		return MbtlNames()[static_cast<size_t>(mbtl)].c_str();

	return CharaTables::Name(owner);
}
