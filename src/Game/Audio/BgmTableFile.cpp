#include "Game/Audio/BgmTableFile.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/BgmLayers.h"

#include <Windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>

namespace {

constexpr uint32_t kLargestTable = 256u * 1024u;
constexpr int kFirstPackSlot = BgmLayers::kFirstPackSlot;

std::string OverridePath()
{
	return GetModRootPath("Mods\\Bgm\\bgm.txt");
}

bool WriteWhole(const std::string& path, const std::vector<uint8_t>& data)
{
	FILE* handle = nullptr;

	if (fopen_s(&handle, path.c_str(), "wb") != 0 || handle == nullptr)
		return false;

	if (!data.empty())
		fwrite(data.data(), 1, data.size(), handle);

	fclose(handle);
	return true;
}

bool LooksLikeTable(const std::vector<uint8_t>& blob)
{
	const std::string text(reinterpret_cast<const char*>(blob.data()), blob.size());
	return text.find("IsLoop") != std::string::npos && BgmTableFile::HasVanillaSlots(blob);
}

size_t PackSection(const std::string& text)
{
	for (size_t at = 0; at < text.size();)
	{
		size_t content = at;

		while (content < text.size() && (text[content] == ' ' || text[content] == '\t'))
			++content;

		if (content + 5 <= text.size())
		{
			if (_strnicmp(text.c_str() + content, "#pack", 5) == 0)
				return at;

			if (_strnicmp(text.c_str() + content, "[BGM_", 5) == 0 &&
				atoi(text.c_str() + content + 5) >= kFirstPackSlot)
			{
				return at;
			}
		}

		const size_t end = text.find('\n', at);

		if (end == std::string::npos)
			break;

		at = end + 1;
	}

	return std::string::npos;
}

bool MissingGameSlots(const std::string& current, const std::string& game)
{
	std::unordered_set<int> present;

	for (const BgmLayers::Section& section : BgmLayers::Sections(current))
	{
		if (section.slot >= 0 && section.slot < kFirstPackSlot && !section.file.empty())
			present.insert(section.slot);
	}

	for (const BgmLayers::Section& section : BgmLayers::Sections(game))
	{
		if (section.slot >= 0 && section.slot < kFirstPackSlot && !section.file.empty() &&
			present.count(section.slot) == 0)
		{
			return true;
		}
	}

	return false;
}

std::vector<uint8_t> MergeWithGameTable(const std::string& current, const std::string& game)
{
	const size_t packSection = PackSection(current);
	const std::string gamePart = packSection == std::string::npos ? current : current.substr(0, packSection);

	std::string merged = BgmLayers::MergeGameSlots(game, gamePart);

	if (packSection != std::string::npos)
	{
		if (!merged.empty() && merged.back() != '\n')
			merged += "\r\n";

		merged.append(current, packSection, current.size() - packSection);
	}

	return std::vector<uint8_t>(merged.begin(), merged.end());
}

}

bool BgmTableFile::HasVanillaSlots(const std::vector<uint8_t>& blob)
{
	const std::string text(reinterpret_cast<const char*>(blob.data()), blob.size());

	size_t at = 0;

	while ((at = text.find("[BGM_", at)) != std::string::npos)
	{
		const size_t start = at;
		at += 5;

		if (start != 0 && text[start - 1] != '\n' && text[start - 1] != '\r')
			continue;

		if (atoi(text.c_str() + at) < kFirstPackSlot)
			return true;
	}

	return false;
}

bool BgmTableFile::ReadGameTable(std::vector<uint8_t>& out)
{
	out.clear();

	const std::string folder = GetModDirectory() + "d\\";

	WIN32_FIND_DATAA found = {};
	const HANDLE search = FindFirstFileA((folder + "*").c_str(), &found);

	if (search == INVALID_HANDLE_VALUE)
		return false;

	do
	{
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			continue;

		if (found.nFileSizeHigh != 0 || found.nFileSizeLow > kLargestTable)
			continue;

		std::vector<uint8_t> blob;

		if (!ReadWholeFile(folder + found.cFileName, blob, 16))
			continue;

		if (!LooksLikeTable(blob))
			continue;

		out.swap(blob);
		LOG("BgmTableFile: the game's slot table is d\\%s, %d bytes",
			found.cFileName, static_cast<int>(out.size()));
		break;
	}
	while (FindNextFileA(search, &found) != 0);

	FindClose(search);
	return !out.empty();
}

bool BgmTableFile::Refresh(std::vector<uint8_t>& table)
{
	std::vector<uint8_t> game;

	if (!ReadGameTable(game))
		return false;

	const std::string currentText(table.begin(), table.end());
	const std::string gameText(game.begin(), game.end());

	table = MergeWithGameTable(currentText, gameText);
	return true;
}

void BgmTableFile::Repair()
{
	const std::string path = OverridePath();

	std::vector<uint8_t> current;

	if (!ReadWholeFile(path, current, 0))
		return;

	std::vector<uint8_t> game;

	if (!ReadGameTable(game))
	{
		LOG("BgmTableFile: the game's slot table could not be found, so %s is left as it is",
			path.c_str());
		return;
	}

	const std::string currentText(current.begin(), current.end());
	const std::string gameText(game.begin(), game.end());

	if (!MissingGameSlots(currentText, gameText))
		return;

	const std::vector<uint8_t> refreshed = MergeWithGameTable(currentText, gameText);

	if (refreshed == current || !WriteWhole(path, refreshed))
		return;

	LOG("BgmTableFile: %s restored missing game slots while keeping custom edits", path.c_str());
}
