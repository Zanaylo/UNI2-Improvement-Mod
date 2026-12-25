#include "Core/Boot/StagedAssets.h"

#include "Core/FileSystem.h"
#include "Core/info.h"

#include <Windows.h>

namespace {

constexpr const char* kStageFolder = UNI2_IM_DATA_FOLDER "\\Updater\\stage\\";
constexpr const char* kAssetsFolder = UNI2_IM_DATA_FOLDER "\\Assets";

bool IsFolder(const std::string& path)
{
	const DWORD attributes = GetFileAttributesA(path.c_str());

	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// CopyFile keeps the write time, so the DLL the updater installed still carries the staged one's.
// Comparing the contents took 600 ms at boot, with the antivirus reading both files.
bool IsCopyOf(const std::string& copy, const std::string& original)
{
	WIN32_FILE_ATTRIBUTE_DATA left = {};
	WIN32_FILE_ATTRIBUTE_DATA right = {};

	if (GetFileAttributesExA(copy.c_str(), GetFileExInfoStandard, &left) == FALSE ||
		GetFileAttributesExA(original.c_str(), GetFileExInfoStandard, &right) == FALSE)
	{
		return false;
	}

	return left.nFileSizeLow == right.nFileSizeLow && left.nFileSizeHigh == right.nFileSizeHigh &&
		CompareFileTime(&left.ftLastWriteTime, &right.ftLastWriteTime) == 0;
}

void MoveTree(const std::string& from, const std::string& to, StagedAssets::Outcome& outcome)
{
	CreateDirectoryA(to.c_str(), nullptr);

	for (const std::string& name : ListFileNames(from))
	{
		const bool moved = MoveFileExA((from + "\\" + name).c_str(), (to + "\\" + name).c_str(),
			MOVEFILE_REPLACE_EXISTING) != FALSE;

		++(moved ? outcome.installed : outcome.failed);
	}

	for (const std::string& name : ListFolderNames(from))
		MoveTree(from + "\\" + name, to + "\\" + name, outcome);

	RemoveDirectoryA(from.c_str());
}

}

// The updater unpacks the release's assets and never copies them. An update is installed by the
// updater of the previous version, so only the DLL it brings can finish the job for those players.
StagedAssets::Outcome StagedAssets::Install(const std::string& gameFolder)
{
	const std::string stage = gameFolder + kStageFolder;
	const std::string staged = stage + kAssetsFolder;
	Outcome outcome;

	if (!IsFolder(staged))
		return outcome;

	if (!IsCopyOf(gameFolder + UNI2_IM_ENTRY_DLL, stage + UNI2_IM_ENTRY_DLL))
		return outcome;

	MoveTree(staged, gameFolder + kAssetsFolder, outcome);
	RemoveDirectoryA((stage + UNI2_IM_DATA_FOLDER).c_str());
	return outcome;
}
