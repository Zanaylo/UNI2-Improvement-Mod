#pragma once

#include <string>

namespace PatchSoundFolders
{
	constexpr const char* kParent = "se";
	constexpr const char* kShared[] = { "se\\normal_se", "se\\battle_se" };

	inline bool Holds(const std::string& folder)
	{
		for (const char* const shared : kShared)
		{
			if (folder == shared)
				return true;
		}

		return false;
	}

	inline bool Enters(const std::string& folder)
	{
		return folder == kParent || Holds(folder);
	}
}
