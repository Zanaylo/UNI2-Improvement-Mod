#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ReplayEngineTag
{
	constexpr size_t kMostEntries = 256;

	struct Tag
	{
		std::string patch;
		uint32_t engine = 0;

		bool operator==(const Tag& other) const { return patch == other.patch && engine == other.engine; }
	};

	struct Entry
	{
		uint64_t since;
		Tag tag;
	};

	void Append(std::vector<uint8_t>& file, const Tag& tag);
	bool Read(const uint8_t* file, size_t size, Tag& out);

	bool Note(std::vector<Entry>& history, uint64_t now, const Tag& tag);
	Tag At(const std::vector<Entry>& history, uint64_t when);

	std::string Format(const std::vector<Entry>& history);
	std::vector<Entry> Parse(const std::string& text);
}
