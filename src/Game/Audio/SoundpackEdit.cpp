#include "Game/Audio/SoundpackEdit.h"

#include "Core/FileSystem.h"
#include "Core/Text/TrKey.h"
#include "Core/TextFile.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/BgmLibrary.h"
#include "Game/Audio/BgmTable.h"
#include "Game/Audio/BgmThemes.h"
#include "Game/Audio/ThemeFile.h"
#include "Game/Audio/UserMusic.h"

#include <Windows.h>

namespace {

constexpr int kLastScene = 100;
constexpr int kRefBytes = 64;

bool Exists(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string RefOf(int bgm)
{
	char ref[kRefBytes] = {};
	BgmLibrary::FormatRef(bgm, ref, sizeof(ref));
	return ref;
}

ThemeFile::Theme Load(const char* id)
{
	return ThemeFile::Parse(TextFile::ReadAll(BgmThemes::IniPath(id)));
}

bool IsActive(const char* id)
{
	const BgmThemes::Theme* const active = BgmThemes::Get(BgmThemes::ActiveIndex());
	return active != nullptr && _stricmp(active->id, id) == 0;
}

bool Store(const char* id, const ThemeFile::Theme& theme)
{
	const bool wasActive = IsActive(id);

	if (!TextFile::WriteReplacing(BgmThemes::IniPath(id), ThemeFile::Serialize(theme)))
	{
		LOG("SoundpackEdit: could not write %s", BgmThemes::IniPath(id).c_str());
		return false;
	}

	BgmThemes::Reload();

	if (wasActive)
		BgmThemes::Apply(BgmThemes::IndexOf(id));

	return true;
}

const UserMusic::Entry* FindUserTrack(const std::vector<UserMusic::Entry>& entries, const std::string& ref)
{
	for (const UserMusic::Entry& entry : entries)
	{
		if (_stricmp(entry.slotName.c_str(), ref.c_str()) == 0)
			return &entry;
	}

	return nullptr;
}

SoundpackPack::Track DescribeTrack(const std::string& ref, const std::vector<UserMusic::Entry>& userTracks)
{
	SoundpackPack::Track track = { ref, std::string(), 0.0 };
	const UserMusic::Entry* const mine = FindUserTrack(userTracks, ref);

	if (mine != nullptr)
	{
		track.file = Exists(mine->sourcePath) ? mine->sourcePath : mine->playPath;
		track.loopSeconds = UserMusic::LoopPoint(mine->slotName);
		return track;
	}

	const std::string converted = GetModRootPath("Mods\\Bgm\\" + ref + ".ogg");
	const BgmLibrary::Track* const listed = BgmLibrary::Get(BgmLibrary::Find(ref.c_str()));

	track.file = Exists(converted) ? converted : std::string();
	track.loopSeconds = listed != nullptr && listed->loops ? listed->loopPos : 0.0;
	return track;
}

}

std::vector<int> SoundpackEdit::Scenes()
{
	std::vector<int> scenes;

	for (int id = 0; id < kLastScene && id < BgmTable::SlotCount(); ++id)
	{
		if (BgmTable::IsPresent(id))
			scenes.push_back(id);
	}

	return scenes;
}

bool SoundpackEdit::Create(const std::string& name, int firstTrack, std::string& outError)
{
	if (BgmThemes::Count() >= BgmThemes::kMaxThemes)
	{
		outError = TrKey("You already have the most soundpacks the mod lists. Delete one first.");
		return false;
	}

	const std::string folder = SoundpackPack::FolderName(name);
	const std::string path = BgmThemes::FolderPath(folder.c_str());

	if (Exists(path))
	{
		outError = TrKey("A soundpack with that name already exists.");
		return false;
	}

	if (!CreateDirectoryTree(path))
	{
		outError = TrKey("The soundpack folder could not be created.");
		return false;
	}

	ThemeFile::Theme theme;
	theme.name = name;

	if (BgmLibrary::IsPlayable(firstTrack))
		ThemeFile::Add(theme, RefOf(firstTrack), Scenes());

	if (!Store(folder.c_str(), theme))
	{
		outError = TrKey("The soundpack could not be saved.");
		return false;
	}

	LOG("SoundpackEdit: made %s", folder.c_str());
	return true;
}

bool SoundpackEdit::Holds(const char* id, int bgm)
{
	const int index = BgmThemes::IndexOf(id);

	for (int entry = 0; entry < BgmThemes::EntryCount(index); ++entry)
	{
		int scene = -1;
		int track = -1;

		if (BgmThemes::EntryAt(index, entry, scene, track) && track == bgm)
			return true;
	}

	return false;
}

bool SoundpackEdit::AddTrack(const char* id, int bgm, std::string& outError)
{
	return AddRef(id, RefOf(bgm), outError);
}

bool SoundpackEdit::AddRef(const char* id, const std::string& ref, std::string& outError)
{
	ThemeFile::Theme theme = Load(id);

	if (ThemeFile::SceneOf(theme, ref) >= 0)
	{
		outError = TrKey("That track is already in this soundpack.");
		return false;
	}

	if (!ThemeFile::Add(theme, ref, Scenes()))
	{
		outError = TrKey("This soundpack already has a track for every scene.");
		return false;
	}

	if (!Store(id, theme))
	{
		outError = TrKey("The soundpack could not be saved.");
		return false;
	}

	return true;
}

bool SoundpackEdit::RemoveTrack(const char* id, int bgm)
{
	ThemeFile::Theme theme = Load(id);
	return ThemeFile::Remove(theme, RefOf(bgm)) && Store(id, theme);
}

bool SoundpackEdit::SetScene(const char* id, int bgm, int scene)
{
	ThemeFile::Theme theme = Load(id);
	return ThemeFile::SetScene(theme, RefOf(bgm), scene) && Store(id, theme);
}

bool SoundpackEdit::Delete(const char* id, std::string& outError)
{
	if (IsActive(id))
		BgmThemes::Clear();

	if (!MoveToRecycleBin(BgmThemes::FolderPath(id)))
	{
		outError = TrKey("The soundpack folder could not be moved to the Recycle Bin.");
		return false;
	}

	LOG("SoundpackEdit: %s moved to the Recycle Bin", id);
	BgmThemes::Reload();
	return true;
}

std::vector<SoundpackPack::Track> SoundpackEdit::TracksOf(const char* id)
{
	const ThemeFile::Theme theme = Load(id);
	const std::vector<UserMusic::Entry> userTracks = UserMusic::Snapshot();
	std::vector<SoundpackPack::Track> tracks;

	for (const ThemeFile::Entry& entry : theme.map)
	{
		if (!SoundpackPack::IsGameSlot(entry.ref))
			tracks.push_back(DescribeTrack(entry.ref, userTracks));
	}

	return tracks;
}
