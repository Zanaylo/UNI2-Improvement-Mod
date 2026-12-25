#include "Game/Patches/PatchDigestCache.h"

#include "Core/logger.h"
#include "Game/Patches/PatchDigest.h"
#include "Game/Patches/PatchLibrary.h"

#include <Windows.h>

#include <map>
#include <string>
#include <thread>
#include <utility>

namespace {

struct Entry
{
	bool ready = false;
	uint32_t digest = 0;
};

SRWLOCK g_lock = SRWLOCK_INIT;
std::map<std::string, Entry> g_entries;
uint32_t g_generation = 0;

PatchDigest::Files FilesOf(int patchIndex, bool isolated)
{
	PatchDigest::Files files;

	for (int i = patchIndex; i >= 0; --i)
	{
		const PatchLibrary::Patch* const patch = PatchLibrary::Get(i);

		if (patch == nullptr || (i != patchIndex && patch->isolated))
			continue;

		PatchLibrary::EnsureIndexed(i);
		PatchDigest::Collect(patch->files, files);

		if (isolated)
			break;
	}

	return files;
}

void Work(const std::string& id, const PatchDigest::Files& files, uint32_t generation)
{
	const uint32_t digest = PatchDigest::Of(files);

	AcquireSRWLockExclusive(&g_lock);

	if (generation == g_generation)
		g_entries[id] = { true, digest };

	ReleaseSRWLockExclusive(&g_lock);

	LOG("PatchDigest: %s is %08x, %zu file(s)", id.c_str(), digest, files.size());
}

}

bool PatchDigestCache::Get(int patchIndex, uint32_t& out)
{
	const PatchLibrary::Patch* const patch = PatchLibrary::Get(patchIndex);

	if (patch == nullptr)
		return false;

	AcquireSRWLockExclusive(&g_lock);
	const auto added = g_entries.try_emplace(patch->id);
	const Entry entry = added.first->second;
	const uint32_t generation = g_generation;
	ReleaseSRWLockExclusive(&g_lock);

	if (added.second)
		std::thread(Work, patch->id, FilesOf(patchIndex, patch->isolated), generation).detach();

	out = entry.digest;
	return entry.ready;
}

void PatchDigestCache::Forget()
{
	AcquireSRWLockExclusive(&g_lock);
	g_entries.clear();
	++g_generation;
	ReleaseSRWLockExclusive(&g_lock);
}
