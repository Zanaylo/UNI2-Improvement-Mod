#include "Network/PaletteHub/PaletteHubFiles.h"

#include "Core/FileSystem.h"
#include "Palette/PaletteFile.h"

#include <Windows.h>

#include <cstring>

namespace {

constexpr const char* kForbidden = "<>:\"/\\|?*";
constexpr const char* kFallbackName = "Online palette";
constexpr const char* kTrimmed = " .";
constexpr int kMaxCopies = 999;
constexpr size_t kMaxStemLength = 64;

bool IsReservedDeviceName(const std::string& name)
{
	const size_t dot = name.find('.');
	std::string stem = dot == std::string::npos ? name : name.substr(0, dot);

	while (!stem.empty() && stem.back() == ' ')
		stem.pop_back();

	static const char* const kReserved[] = {
		"CON", "PRN", "AUX", "NUL",
		"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
		"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
	};

	for (const char* reserved : kReserved)
	{
		if (_stricmp(stem.c_str(), reserved) == 0)
			return true;
	}

	return false;
}

std::string Clean(const std::string& name)
{
	std::string out;

	for (const char raw : name)
	{
		const unsigned char c = static_cast<unsigned char>(raw);
		out.push_back(c < 0x20 || c == 0x7f || strchr(kForbidden, raw) != nullptr ? '_' : raw);
	}

	const size_t first = out.find_first_not_of(kTrimmed);

	if (first == std::string::npos)
		return kFallbackName;

	const size_t last = out.find_last_not_of(kTrimmed);
	std::string stem = out.substr(first, last - first + 1);

	if (stem.size() > kMaxStemLength)
	{
		stem.resize(kMaxStemLength);
		const size_t trimmedEnd = stem.find_last_not_of(kTrimmed);
		stem = trimmedEnd == std::string::npos ? kFallbackName : stem.substr(0, trimmedEnd + 1);
	}

	if (IsReservedDeviceName(stem))
		stem += "_";

	return stem;
}

std::string AwayFromCompanionSuffix(const std::string& stem)
{
	return PaletteFile::IsCompanion((stem + PaletteFile::kExtension).c_str()) ? stem + "_" : stem;
}

bool IsMainPalette(const std::string& file)
{
	const size_t extension = strlen(PaletteFile::kExtension);

	return file.size() > extension && _stricmp(file.c_str() + file.size() - extension, PaletteFile::kExtension) == 0 &&
		!PaletteFile::IsCompanion(file.c_str());
}

bool FileExists(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

}

std::string PaletteHubFiles::FileNameFor(const std::string& paletteName, const Exists& exists)
{
	const std::string stem = AwayFromCompanionSuffix(Clean(paletteName));
	const std::string first = stem + PaletteFile::kExtension;

	if (!exists(first))
		return first;

	for (int copy = 2; copy <= kMaxCopies; ++copy)
	{
		const std::string candidate = stem + " (" + std::to_string(copy) + ")" + PaletteFile::kExtension;

		if (!exists(candidate))
			return candidate;
	}

	return stem + " (" + std::to_string(kMaxCopies + 1) + ")" + PaletteFile::kExtension;
}

PaletteHubFiles::LocalCopies::Shelf& PaletteHubFiles::LocalCopies::ShelfOf(const std::string& folder)
{
	const auto found = m_folders.find(folder);

	if (found != m_folders.end())
		return found->second;

	Shelf& shelf = m_folders[folder];

	for (const std::string& name : ListFileNames(folder))
	{
		std::vector<uint8_t> bytes;

		if (IsMainPalette(name) && ReadWholeFile(folder + "\\" + name, bytes))
			shelf.emplace_back(name, std::move(bytes));
	}

	return shelf;
}

bool PaletteHubFiles::LocalCopies::Find(const std::string& folder, const std::vector<uint8_t>& file,
	std::string& outName)
{
	for (const auto& [name, bytes] : ShelfOf(folder))
	{
		if (bytes == file)
		{
			outName = name;
			return true;
		}
	}

	return false;
}

void PaletteHubFiles::LocalCopies::Add(const std::string& folder, const std::string& name,
	const std::vector<uint8_t>& file)
{
	ShelfOf(folder).emplace_back(name, file);
}

PaletteHubFiles::SaveResult PaletteHubFiles::Save(const std::string& folder, const PaletteHubProtocol::Item& item,
	LocalCopies& copies, std::string& outFile)
{
	if (copies.Find(folder, item.file, outFile))
		return SaveResult::AlreadyHave;

	CreateDirectoryA(folder.c_str(), nullptr);

	outFile = FileNameFor(item.name, [&folder, &item](const std::string& name)
	{
		if (FileExists(folder + "\\" + name))
			return true;

		return !item.companion.empty() && FileExists(folder + "\\" + PaletteFile::CompanionOf(name));
	});

	const std::string mainPath = folder + "\\" + outFile;

	if (!WriteWholeFile(mainPath, item.file))
		return SaveResult::Failed;

	if (!item.companion.empty() && !WriteWholeFile(folder + "\\" + PaletteFile::CompanionOf(outFile), item.companion))
	{
		DeleteFileA(mainPath.c_str());
		return SaveResult::Failed;
	}

	copies.Add(folder, outFile, item.file);
	return SaveResult::Saved;
}
