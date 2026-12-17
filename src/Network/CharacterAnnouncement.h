#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace CharacterAnnouncement
{
	struct Entry
	{
		int number;
		uint64_t fingerprint;
	};

	struct File
	{
		std::string name;
		std::string content;
	};

	uint64_t Fingerprint(std::vector<File> files);

	std::string Encode(const std::vector<Entry>& entries);
	std::vector<Entry> Decode(const char* text);

	std::vector<int> Shared(const std::vector<Entry>& own, const std::vector<std::vector<Entry>>& others);
}
