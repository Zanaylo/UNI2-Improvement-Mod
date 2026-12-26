#pragma once

#include <cstring>
#include <string>

namespace RivalVoiceText
{
	constexpr const char* kOnlyAgainstWagner = "enemy == 16";
	constexpr const char* kAgainstEveryone = "true";

	inline bool Always(std::string& soundList)
	{
		const size_t at = soundList.find(kOnlyAgainstWagner);

		if (at == std::string::npos)
			return false;

		soundList.replace(at, strlen(kOnlyAgainstWagner), kAgainstEveryone);
		return true;
	}
}
