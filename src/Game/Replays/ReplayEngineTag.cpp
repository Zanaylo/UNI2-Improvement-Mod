#include "Game/Replays/ReplayEngineTag.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace {

constexpr char kMagic[8] = { 'U', 'N', 'I', '2', 'I', 'M', 'E', 'N' };
constexpr size_t kPatchBytes = 48;
constexpr const char* kInstalledGame = "-";

// Goes after the compressed record: builds without this tag stop reading at the end of it.
struct Block
{
	char magic[8];
	uint32_t engine;
	uint32_t reserved;
	char patch[kPatchBytes];
};

static_assert(sizeof(Block) == 64, "the tag is written to replay files");

const ReplayEngineTag::Tag kNone;

}

void ReplayEngineTag::Append(std::vector<uint8_t>& file, const Tag& tag)
{
	if (tag.patch.empty() || tag.patch.size() >= kPatchBytes)
		return;

	Block block = {};
	memcpy(block.magic, kMagic, sizeof(kMagic));
	memcpy(block.patch, tag.patch.data(), tag.patch.size());
	block.engine = tag.engine;

	const uint8_t* const bytes = reinterpret_cast<const uint8_t*>(&block);
	file.insert(file.end(), bytes, bytes + sizeof(block));
}

bool ReplayEngineTag::Read(const uint8_t* file, size_t size, Tag& out)
{
	if (file == nullptr || size < sizeof(Block))
		return false;

	Block block = {};
	memcpy(&block, file + size - sizeof(block), sizeof(block));

	if (memcmp(block.magic, kMagic, sizeof(kMagic)) != 0 || block.patch[kPatchBytes - 1] != '\0')
		return false;

	out = { block.patch, block.engine };
	return !out.patch.empty();
}

bool ReplayEngineTag::Note(std::vector<Entry>& history, uint64_t now, const Tag& tag)
{
	if ((history.empty() ? kNone : history.back().tag) == tag)
		return false;

	history.push_back({ now, tag });

	if (history.size() > kMostEntries)
		history.erase(history.begin(), history.end() - kMostEntries);

	return true;
}

ReplayEngineTag::Tag ReplayEngineTag::At(const std::vector<Entry>& history, uint64_t when)
{
	for (auto entry = history.rbegin(); entry != history.rend(); ++entry)
	{
		if (entry->since <= when)
			return entry->tag;
	}

	return {};
}

std::string ReplayEngineTag::Format(const std::vector<Entry>& history)
{
	std::string text;

	for (const Entry& entry : history)
	{
		char line[128] = {};
		_snprintf_s(line, _TRUNCATE, "%016" PRIx64 " %08x %s\n", entry.since, entry.tag.engine,
			entry.tag.patch.empty() ? kInstalledGame : entry.tag.patch.c_str());
		text += line;
	}

	return text;
}

std::vector<ReplayEngineTag::Entry> ReplayEngineTag::Parse(const std::string& text)
{
	std::vector<Entry> history;
	std::istringstream lines(text);
	std::string line;

	while (std::getline(lines, line))
	{
		std::istringstream fields(line);
		Entry entry = {};

		if (!(fields >> std::hex >> entry.since >> entry.tag.engine >> entry.tag.patch))
			continue;

		if (entry.tag.patch == kInstalledGame)
			entry.tag.patch.clear();

		history.push_back(entry);
	}

	return history;
}
