#pragma once

#include <Windows.h>

#include <string>
#include <utility>
#include <vector>

namespace EffectSources
{
	struct Record
	{
		std::string source;
		std::vector<std::pair<std::string, std::string>> defines;
	};

	void Note(const void* effect, const void* source, UINT bytes, const void* defines);
	bool Of(const void* effect, Record& record);
	const void* First();
}
