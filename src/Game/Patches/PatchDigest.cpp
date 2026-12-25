#include "Game/Patches/PatchDigest.h"

#include "Core/FileSystem.h"

#include <cstring>
#include <vector>

namespace {

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;
constexpr uint64_t kUnreadable = ~0ull;

constexpr const char* kBattleFiles[] = { ".ha6", ".txt", ".lst" };

bool IsBattleFile(const std::string& key)
{
	const size_t dot = key.rfind('.');

	if (dot == std::string::npos)
		return false;

	for (const char* const extension : kBattleFiles)
	{
		if (_stricmp(key.c_str() + dot, extension) == 0)
			return true;
	}

	return false;
}

void Mix(uint64_t& hash, const void* data, size_t size)
{
	const uint8_t* const bytes = static_cast<const uint8_t*>(data);

	for (size_t i = 0; i < size; ++i)
		hash = (hash ^ bytes[i]) * kFnvPrime;
}

}

void PatchDigest::Collect(const FileIndex& index, Files& files)
{
	for (const auto& entry : index.Entries())
	{
		if (IsBattleFile(entry.first))
			files.insert(entry);
	}
}

uint32_t PatchDigest::Of(const Files& files)
{
	uint64_t hash = kFnvOffset;
	std::vector<uint8_t> bytes;

	for (const auto& file : files)
	{
		bytes.clear();

		const bool read = ReadWholeFile(file.second, bytes);
		const uint64_t size = read ? bytes.size() : kUnreadable;

		Mix(hash, file.first.c_str(), file.first.size() + 1);
		Mix(hash, &size, sizeof(size));

		if (read)
			Mix(hash, bytes.data(), bytes.size());
	}

	return static_cast<uint32_t>(hash ^ (hash >> 32));
}
