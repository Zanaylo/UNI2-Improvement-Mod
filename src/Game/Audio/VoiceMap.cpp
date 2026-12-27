#include "Game/Audio/VoiceMap.h"

#include "Core/FileIndex.h"
#include "Core/utils.h"
#include "Game/Audio/SeList.h"
#include "Game/Audio/SoundSituations.h"
#include "Game/Audio/VoicePairing.h"
#include "Game/Files/UnielCipher.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <map>

namespace {

constexpr const char* kVoices = "se\\battle_se";
constexpr const char* kSharedEffects = "se\\normal_se";
constexpr const char* kSharedListFolder = "se";
constexpr const char* kSharedList = "normal_se_list.txt";
constexpr const char* kMenuSound = "_system_";
constexpr const char* kListMark = "file";
constexpr const char* kSituationMark = "selist";

std::string Combine(const std::string& folder, const std::string& name)
{
	if (folder.empty())
		return name;

	std::string out = folder;

	if (out.back() != '\\')
		out.push_back('\\');

	return out + name;
}

std::string WithoutExtension(const std::string& name)
{
	const size_t dot = name.find_last_of('.');

	return dot == std::string::npos ? name : name.substr(0, dot);
}

std::string LastSegment(const std::string& path)
{
	const size_t slash = path.find_last_of('\\');

	return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string CharaFolder(int chara)
{
	char folder[16] = {};
	sprintf_s(folder, "chr%03d", chara);
	return folder;
}

bool WearsTag(const std::string& name, const std::string& tag)
{
	if (_stricmp(name.c_str(), tag.c_str()) == 0)
		return true;

	if (name.size() <= tag.size())
		return false;

	if (_stricmp(name.c_str() + name.size() - tag.size(), tag.c_str()) != 0)
		return false;

	const char before = name[name.size() - tag.size() - 1];
	return before >= '0' && before <= '9';
}

std::string TheirFolder(VoiceMap::Reader& reader, const std::string& tag)
{
	std::vector<std::string> folders;

	if (!reader.SubFolders(kVoices, folders))
		return std::string();

	for (const std::string& folder : folders)
	{
		if (WearsTag(LastSegment(folder), tag))
			return folder;
	}

	return std::string();
}

struct Texts
{
	SeList::File list;
	SoundSituations::Table situations;
};

bool ReadFirst(VoiceMap::Reader& reader, const std::string& folder,
	const std::vector<std::string>& names, std::vector<uint8_t>& out)
{
	for (const std::string& name : names)
	{
		if (reader.Read(folder, name, out))
			return true;
	}

	return false;
}

std::string TextWith(std::vector<uint8_t>& bytes, const char* mark)
{
	const std::string text = SeList::Text(bytes);

	if (text.find(mark) != std::string::npos)
		return text;

	UnielCipher::Decrypt(bytes);
	return SeList::Text(bytes);
}

Texts TextsFor(VoiceMap::Reader& reader, const std::string& tag)
{
	Texts texts;
	std::vector<std::string> folders;

	if (!reader.SubFolders("data", folders))
		return texts;

	for (const std::string& folder : folders)
	{
		const std::string name = LastSegment(folder);

		if (_strnicmp(name.c_str(), tag.c_str(), tag.size()) != 0)
			continue;

		std::vector<uint8_t> bytes;

		if (!ReadFirst(reader, folder, { "_se_list.txt", name + "_se_list.txt" }, bytes))
			continue;

		SeList::Parse(TextWith(bytes, kListMark), texts.list);

		if (ReadFirst(reader, folder, { name + "_selist.txt", name + "_se_category.txt" }, bytes))
			texts.situations = SoundSituations::Parse(TextWith(bytes, kSituationMark));

		return texts;
	}

	return texts;
}

void AddUses(const SoundSituations::Uses& uses, bool first, SoundSituations::Uses& out)
{
	out.names.insert(out.names.end(), uses.names.begin(), uses.names.end());
	out.matchup = uses.matchup && (first || out.matchup);
}

std::vector<VoicePairing::Line> LinesOf(const std::vector<std::string>& files, const Texts& texts)
{
	std::vector<VoicePairing::Line> lines(files.size());
	std::map<std::string, size_t> places;

	for (size_t i = 0; i < files.size(); ++i)
	{
		const std::string stem = WithoutExtension(files[i]);

		lines[i].number = SeList::Number(stem);
		places[FileIndex::Key(stem)] = i;
	}

	for (const SeList::Row& row : texts.list.rows)
	{
		const auto place = places.find(FileIndex::Key(row.stem));

		if (place == places.end())
			continue;

		VoicePairing::Line& line = lines[place->second];

		if (line.words.empty())
			line.words = SeList::NoteKey(row.note);

		const SoundSituations::Uses uses = SoundSituations::Of(texts.situations, row.index);

		if (!uses.names.empty())
			AddUses(uses, line.uses.names.empty(), line.uses);
	}

	return lines;
}

using Stems = std::map<std::string, std::string>;

std::map<std::string, std::string> FilesByStem(VoiceMap::Reader& reader, const std::string& folder)
{
	std::map<std::string, std::string> out;
	std::vector<std::string> files;

	reader.List(folder, files);

	for (const std::string& file : files)
		out[FileIndex::Key(WithoutExtension(file))] = file;

	return out;
}

Stems SameNames(VoiceMap::Reader& reader, const std::string& folder)
{
	Stems stems;

	for (const auto& entry : FilesByStem(reader, folder))
		stems[entry.first] = entry.first;

	return stems;
}

std::map<int, std::string> SharedSlots(VoiceMap::Reader& reader)
{
	std::map<int, std::string> slots;
	std::vector<uint8_t> bytes;

	if (!reader.Read(kSharedListFolder, kSharedList, bytes))
		return slots;

	SeList::File list;
	SeList::Parse(TextWith(bytes, kListMark), list);

	for (const SeList::Row& row : list.rows)
	{
		if (row.index >= 0)
			slots[row.index] = FileIndex::Key(row.stem);
	}

	return slots;
}

Stems SameSlots(VoiceMap::Reader& ours, VoiceMap::Reader& theirs)
{
	Stems stems;
	const std::map<int, std::string> theirSlots = SharedSlots(theirs);

	for (const auto& slot : SharedSlots(ours))
	{
		const auto found = theirSlots.find(slot.first);

		if (found == theirSlots.end() || slot.second.find(kMenuSound) != std::string::npos)
			continue;

		stems[slot.second] = found->second;
	}

	return stems;
}

void AddEffects(VoiceMap::Reader& ours, VoiceMap::Reader& theirs, const std::string& folder,
	const Stems& stems, std::vector<VoiceMap::Copy>& out)
{
	const std::map<std::string, std::string> ourFiles = FilesByStem(ours, folder);
	const std::map<std::string, std::string> theirFiles = FilesByStem(theirs, folder);

	for (const auto& stem : stems)
	{
		const auto mine = ourFiles.find(stem.first);
		const auto other = theirFiles.find(stem.second);

		if (mine == ourFiles.end() || other == theirFiles.end())
			continue;

		std::vector<uint8_t> newer;
		std::vector<uint8_t> older;

		if (!ours.Read(folder, mine->second, newer) || !theirs.Read(folder, other->second, older))
			continue;

		if (newer == older)
			continue;

		VoiceMap::Copy copy;
		copy.sourceFolder = folder;
		copy.sourceFile = other->second;
		copy.target = Combine(folder, mine->second);

		out.push_back(copy);
	}
}

}

VoiceMap::LooseReader::LooseReader(const std::string& root)
	: m_root(root)
{
}

bool VoiceMap::LooseReader::SubFolders(const std::string& parent, std::vector<std::string>& out)
{
	out.clear();

	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA(Combine(Combine(m_root, parent), "*").c_str(), &found);

	if (search == INVALID_HANDLE_VALUE)
		return false;

	do
	{
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
			continue;

		if (found.cFileName[0] == '.')
			continue;

		out.push_back(Combine(parent, found.cFileName));
	}
	while (FindNextFileA(search, &found));

	FindClose(search);
	return !out.empty();
}

bool VoiceMap::LooseReader::List(const std::string& folder, std::vector<std::string>& out)
{
	out.clear();

	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA(Combine(Combine(m_root, folder), "*").c_str(), &found);

	if (search == INVALID_HANDLE_VALUE)
		return false;

	do
	{
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			continue;

		out.push_back(found.cFileName);
	}
	while (FindNextFileA(search, &found));

	FindClose(search);
	return !out.empty();
}

bool VoiceMap::LooseReader::Read(const std::string& folder, const std::string& file,
	std::vector<uint8_t>& out)
{
	return ReadWholeFile(Combine(Combine(m_root, folder), file), out);
}

bool VoiceMap::ArchiveReader::Open(const std::string& folder)
{
	if (!m_archive.Open(folder))
		return false;

	m_archive.Folders(m_folders);
	return true;
}

bool VoiceMap::ArchiveReader::SubFolders(const std::string& parent, std::vector<std::string>& out)
{
	out.clear();

	const std::string head = parent + "\\";

	for (const std::string& folder : m_folders)
	{
		if (_strnicmp(folder.c_str(), head.c_str(), head.size()) != 0)
			continue;

		if (folder.find('\\', head.size()) != std::string::npos)
			continue;

		out.push_back(folder);
	}

	return !out.empty();
}

bool VoiceMap::ArchiveReader::List(const std::string& folder, std::vector<std::string>& out)
{
	return m_archive.List(folder.c_str(), out);
}

bool VoiceMap::ArchiveReader::Read(const std::string& folder, const std::string& file,
	std::vector<uint8_t>& out)
{
	return m_archive.Read(folder.c_str(), file.c_str(), out);
}

std::unique_ptr<VoiceMap::Reader> VoiceMap::Open(const std::string& root)
{
	const std::string archive = Combine(root, "d");

	if (GetFileAttributesA(archive.c_str()) != INVALID_FILE_ATTRIBUTES)
	{
		std::unique_ptr<ArchiveReader> reader(new ArchiveReader());

		if (reader->Open(archive))
			return std::unique_ptr<Reader>(reader.release());
	}

	return std::unique_ptr<Reader>(new LooseReader(root));
}

std::string VoiceMap::TagOf(Reader& ours, int chara)
{
	std::vector<std::string> files;

	if (!ours.List(Combine(kVoices, CharaFolder(chara)), files) || files.empty())
		return std::string();

	const std::string stem = WithoutExtension(files.front());
	const size_t underscore = stem.find('_');

	if (underscore == std::string::npos || underscore == 0)
		return std::string();

	return stem.substr(0, underscore);
}

void VoiceMap::Build(Reader& ours, Reader& theirs, int chara, const std::string& tag,
	std::vector<Copy>& out)
{
	out.clear();

	if (tag.empty())
		return;

	const std::string ourFolder = Combine(kVoices, CharaFolder(chara));
	const std::string theirFolder = TheirFolder(theirs, tag);

	std::vector<std::string> ourFiles;
	std::vector<std::string> theirFiles;

	if (theirFolder.empty() || !ours.List(ourFolder, ourFiles) || !theirs.List(theirFolder, theirFiles))
		return;

	const std::vector<int> found = VoicePairing::Match(
		LinesOf(ourFiles, TextsFor(ours, CharaFolder(chara))),
		LinesOf(theirFiles, TextsFor(theirs, tag)));

	for (size_t i = 0; i < ourFiles.size(); ++i)
	{
		if (found[i] < 0)
			continue;

		Copy copy;
		copy.sourceFolder = theirFolder;
		copy.sourceFile = theirFiles[found[i]];
		copy.target = Combine(ourFolder, ourFiles[i]);

		out.push_back(copy);
	}
}

void VoiceMap::BuildEffects(Reader& ours, Reader& theirs, std::vector<Copy>& out)
{
	out.clear();

	AddEffects(ours, theirs, kVoices, SameNames(ours, kVoices), out);
	AddEffects(ours, theirs, kSharedEffects, SameSlots(ours, theirs), out);
}
