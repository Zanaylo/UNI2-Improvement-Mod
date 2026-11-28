#pragma once

#include "Game/Audio/ThemeFile.h"

#include <string>
#include <vector>

namespace SoundpackPack
{
	struct Track
	{
		std::string ref;
		std::string file;
		double loopSeconds;
	};

	struct ZipFile
	{
		std::string from;
		std::string to;
	};

	struct Plan
	{
		std::vector<ZipFile> files;
		std::string themePath;
		std::string themeText;
		std::vector<std::string> missing;
	};

	bool IsGameSlot(const std::string& ref);
	std::string FolderName(const std::string& name);
	Plan Build(ThemeFile::Theme theme, const std::string& themeId, const std::vector<Track>& tracks,
		const std::string& cover);
}
