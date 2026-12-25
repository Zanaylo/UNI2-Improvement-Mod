#include "Network/RoomSearchDedup.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/NetLog.h"
#include "Network/Steam/SteamInterfaces.h"

#include <Windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

using RoomSearchRunFn = int(__fastcall*)(void*, void*);

constexpr uintptr_t kResultStatusOffset = 0x0c;
constexpr uintptr_t kResultCountOffset = 0x78;
constexpr uintptr_t kResultListOffset = 0x7c;
constexpr size_t kResultEntryStride = 0x25;
constexpr int kMaxResults = 20;
constexpr const char* kOwnerDataKey = "RoomPropertyKey_OwnerId";

GameHook<RoomSearchRunFn> g_searchHook("RoomSearchRun");
volatile LONG g_removedCount = 0;

bool MatchesPrologue(uintptr_t addr)
{
	static constexpr uint8_t kExpected[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68 };
	uint8_t actual[sizeof(kExpected)] = {};

	return TryReadMemory(actual, reinterpret_cast<const void*>(addr), sizeof(actual)) &&
		memcmp(actual, kExpected, sizeof(kExpected)) == 0;
}

bool BetterCandidate(const RoomSearchDedup::Entry& candidate, const RoomSearchDedup::Entry& current)
{
	if (candidate.memberCount != current.memberCount)
		return candidate.memberCount > current.memberCount;

	return candidate.lobbyId > current.lobbyId;
}

uint64_t ResolveOwner(uint64_t lobbyId)
{
	const uint64_t owner = SteamInterfaces::GetLobbyOwner(lobbyId);

	if (owner != 0)
		return owner;

	const char* const text = SteamInterfaces::GetLobbyData(lobbyId, kOwnerDataKey);
	return (text != nullptr && text[0] != '\0') ? strtoull(text, nullptr, 10) : 0;
}

void DeduplicateResults(void* self)
{
	if (self == nullptr || !SteamInterfaces::IsReady())
		return;

	auto* const base = reinterpret_cast<uint8_t*>(self);
	uint32_t status = 1;
	uint32_t count = 0;

	if (!TryReadMemory(&status, base + kResultStatusOffset, sizeof(status)) || status != 0 ||
		!TryReadMemory(&count, base + kResultCountOffset, sizeof(count)) ||
		count <= 1 || count > static_cast<uint32_t>(kMaxResults))
	{
		return;
	}

	const int total = static_cast<int>(count);
	RoomSearchDedup::Entry entries[kMaxResults] = {};

	for (int i = 0; i < total; ++i)
	{
		char idText[kResultEntryStride] = {};
		if (!TryReadMemory(idText, base + kResultListOffset + static_cast<size_t>(i) * kResultEntryStride,
			sizeof(idText)))
		{
			return;
		}

		idText[kResultEntryStride - 1] = '\0';
		const uint64_t lobbyId = strtoull(idText, nullptr, 10);
		entries[i].lobbyId = lobbyId;
		entries[i].ownerSteamId = lobbyId != 0 ? ResolveOwner(lobbyId) : 0;
		entries[i].memberCount = lobbyId != 0 ? SteamInterfaces::GetNumLobbyMembers(lobbyId) : 0;
	}

	bool keep[kMaxResults] = {};
	const int kept = RoomSearchDedup::SelectUnique(entries, total, keep);

	if (kept >= total)
		return;

	int writeIdx = 0;
	for (int i = 0; i < total; ++i)
	{
		if (!keep[i])
			continue;

		if (writeIdx != i)
		{
			memmove(base + kResultListOffset + static_cast<size_t>(writeIdx) * kResultEntryStride,
				base + kResultListOffset + static_cast<size_t>(i) * kResultEntryStride,
				kResultEntryStride);
		}
		++writeIdx;
	}

	const uint32_t newCount = static_cast<uint32_t>(writeIdx);
	TryWriteMemory(base + kResultCountOffset, &newCount, sizeof(newCount));

	const int removed = total - writeIdx;
	InterlockedExchangeAdd(&g_removedCount, removed);
	NetLog::Write("room search dedup: removed %d duplicate room(s), %d remaining", removed, writeIdx);
}

int __fastcall HookedRoomSearchRun(void* self, void* edx)
{
	const int result = g_searchHook.Original()(self, edx);

	if (result == 0)
		DeduplicateResults(self);

	return result;
}

}

int RoomSearchDedup::SelectUnique(const Entry* entries, int count, bool* outKeep)
{
	if (entries == nullptr || outKeep == nullptr || count <= 0)
		return 0;

	for (int i = 0; i < count; ++i)
		outKeep[i] = true;

	for (int i = 0; i < count; ++i)
	{
		if (!outKeep[i])
			continue;

		for (int j = i + 1; j < count; ++j)
		{
			if (!outKeep[j])
				continue;

			const bool sameLobby = entries[i].lobbyId != 0 && entries[i].lobbyId == entries[j].lobbyId;
			const bool sameOwner = entries[i].ownerSteamId != 0 &&
				entries[i].ownerSteamId == entries[j].ownerSteamId;

			if (!sameLobby && !sameOwner)
				continue;

			if (BetterCandidate(entries[j], entries[i]))
			{
				outKeep[i] = false;
				break;
			}

			outKeep[j] = false;
		}
	}

	int kept = 0;
	for (int i = 0; i < count; ++i)
	{
		if (outKeep[i])
			++kept;
	}

	return kept;
}

bool RoomSearchDedup::Install()
{
	if (g_searchHook.IsLive())
		return true;

	if (!IsMeasuredGameBuild())
		return false;

	const uintptr_t addr = RvaToAddress(GameOffsets::kFnRoomSearchRun);
	if (!IsAddressInGameModule(addr) || !MatchesPrologue(addr))
	{
		LOG("RoomSearchDedup: room search handler is not where this game version expects it");
		return false;
	}

	const bool ok = g_searchHook.Install(reinterpret_cast<void*>(addr), &HookedRoomSearchRun);
	LOG("RoomSearchDedup: %s", ok ? "installed" : "failed to hook");
	return ok;
}

int RoomSearchDedup::GetRemovedCount()
{
	return static_cast<int>(InterlockedCompareExchange(&g_removedCount, 0, 0));
}
