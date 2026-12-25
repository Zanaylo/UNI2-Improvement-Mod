#include "Network/SpectatorStore.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"
#include "Network/NetLog.h"
#include "Network/RoomWatch/HistoryPlan.h"
#include "Network/RoomWatch/InputStore.h"

#include <Windows.h>

#include <algorithm>
#include <climits>
#include <cstring>

namespace {

typedef int(__fastcall* PollFn)(void*, void*, int, int);
typedef int(__fastcall* SyncInputFn)(void*, void*, void*, int, int*);
typedef void(__cdecl* OnEventFn)(void*);

constexpr int kDepth = 65536;
constexpr int kRingSlots = GameOffsets::kSpectatorInputSlots;
constexpr int kFeedStartFrames = 8;
constexpr int kHostHandle = 1;
constexpr DWORD kFeedSilentTimeoutMs = 8000;
constexpr DWORD kFeedEndGraceMs = 2500;
constexpr DWORD kFeedSyncTimeoutMs = 8000;
constexpr DWORD kFeedAbortGraceMs = 1000;

struct SpectatorEvent
{
	int32_t code;
	int32_t values[7];
};

static_assert(sizeof(InputStore::Slot) == GameOffsets::kSpectatorInputBytes, "a store slot is one GGPO input");

GameHook<PollFn> g_pollHook("SpectatorStorePoll");
GameHook<SyncInputFn> g_syncInputHook("SpectatorStoreSyncInput");

InputStore g_store(kDepth);
int g_firstLive = HistoryPlan::kUnknownFrame;
bool g_active = false;
bool g_held = false;
bool g_feedOnly = false;
bool g_hostEnded = false;
bool g_abortAfterSync = false;
bool g_disconnected = false;
DWORD g_feedStartedAt = 0;
DWORD g_lastHistoryAt = 0;
DWORD g_hostEndedAt = 0;
DWORD g_abortStartedAt = 0;

int ReadInt(uintptr_t address)
{
	int value = 0;
	TryReadMemory(&value, reinterpret_cast<const void*>(address), sizeof(value));

	return value;
}

InputStore::Slot* RingSlot(uintptr_t backend, int frame)
{
	const uintptr_t index = static_cast<uintptr_t>(frame & (kRingSlots - 1));

	return reinterpret_cast<InputStore::Slot*>(backend + GameOffsets::kSpectatorInputs + index * sizeof(InputStore::Slot));
}

void NoteLive(int frame)
{
	if (g_firstLive != HistoryPlan::kUnknownFrame && frame >= g_firstLive)
		return;

	g_firstLive = frame;
	NetLog::Write("spectator store: the first live frame from the host is %d", frame);
}

void CopyRing(uintptr_t backend)
{
	const int received = ReadInt(backend + GameOffsets::kGgpoSpectatorHostEndpoint + GameOffsets::kGgpoEndpointLastReceived);

	if (received < 0)
		return;

	for (int frame = (std::max)(0, received - kRingSlots + 1); frame <= received; ++frame)
	{
		if (g_store.Has(frame))
			continue;

		InputStore::Slot slot = {};

		if (!TryReadMemory(&slot, RingSlot(backend, frame), sizeof(slot)))
			return;

		if (slot.frame != frame)
			continue;

		g_store.Put(slot);
		NoteLive(slot.frame);
	}
}

bool FireSpectatorEvent(uintptr_t backend, int code, int value0 = 0)
{
	const OnEventFn onEvent = reinterpret_cast<OnEventFn>(static_cast<uintptr_t>(
		static_cast<uint32_t>(ReadInt(backend + GameOffsets::kSpectatorOnEvent))));

	if (!IsAddressInGameModule(reinterpret_cast<uintptr_t>(onEvent)))
		return false;

	SpectatorEvent event = {};
	event.code = code;
	event.values[0] = value0;

	__try
	{
		onEvent(&event);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

bool IsSynchronizing(uintptr_t backend)
{
	return *reinterpret_cast<const uint8_t*>(backend + GameOffsets::kSpectatorSynchronizing) != 0;
}

void MarkFeedRunning(uintptr_t addr)
{
	FireSpectatorEvent(addr, GameOffsets::kGgpoEventSynchronized, kHostHandle);
	FireSpectatorEvent(addr, GameOffsets::kGgpoEventRunning);
	const uint8_t cleared = 0;
	TryWriteMemory(reinterpret_cast<void*>(addr + GameOffsets::kSpectatorSynchronizing), &cleared, sizeof(cleared));
	const uint32_t running = GameOffsets::kGgpoStateRunning;
	TryWriteMemory(reinterpret_cast<void*>(addr + GameOffsets::kGgpoSpectatorHostEndpoint +
		GameOffsets::kGgpoEndpointState), &running, sizeof(running));
}

void DisconnectFeed(uintptr_t addr, const char* reason)
{
	if (g_disconnected)
		return;

	g_disconnected = true;
	const uint32_t disconnected = GameOffsets::kGgpoStateDisconnected;
	TryWriteMemory(reinterpret_cast<void*>(addr + GameOffsets::kGgpoSpectatorHostEndpoint +
		GameOffsets::kGgpoEndpointState), &disconnected, sizeof(disconnected));
	FireSpectatorEvent(addr, GameOffsets::kGgpoEventDisconnected, kHostHandle);
	NetLog::Write("spectator store: feed-only mode disconnected (%s)", reason != nullptr ? reason : "unknown");
}

int __fastcall HookedPoll(void* backend, void* edx, int first, int second)
{
	const uintptr_t addr = reinterpret_cast<uintptr_t>(backend);

	if (g_feedOnly)
	{
		const DWORD now = GetTickCount();

		if (g_abortAfterSync)
		{
			if (!g_disconnected && now - g_abortStartedAt >= kFeedAbortGraceMs)
				DisconnectFeed(addr, "host unavailable before sync");
			return 0;
		}

		if (IsSynchronizing(addr))
		{
			if (g_store.ReadyFrom(0) >= kFeedStartFrames)
			{
				MarkFeedRunning(addr);
				NetLog::Write("spectator store: feed-only mode running with %d buffered frame(s)", g_store.ReadyFrom(0));
				return 0;
			}

			const DWORD ref = g_lastHistoryAt != 0 ? g_lastHistoryAt : g_feedStartedAt;
			if (g_hostEnded || (ref != 0 && now - ref >= kFeedSyncTimeoutMs))
			{
				// Scene 15 ignores DISCONNECTED while IsSynchronizing is true; finish sync first so battle exits cleanly.
				g_abortAfterSync = true;
				g_abortStartedAt = now;
				MarkFeedRunning(addr);
				NetLog::Write("spectator store: feed-only mode aborting cleanly before sync (%s)",
					g_hostEnded ? "host ended match" : "host timed out");
			}
			return 0;
		}

		if (!g_disconnected)
		{
			const int next = ReadInt(addr + GameOffsets::kSpectatorNextFrame);
			const bool drained = g_store.ReadyFrom(next) == 0;

			if (drained)
			{
				if (g_hostEnded)
				{
					if (g_hostEndedAt == 0)
						g_hostEndedAt = now;
					if (now - g_hostEndedAt >= kFeedEndGraceMs)
						DisconnectFeed(addr, "host ended match");
				}
				else
				{
					const DWORD ref = g_lastHistoryAt != 0 ? g_lastHistoryAt : g_feedStartedAt;
					if (ref != 0 && now - ref >= kFeedSilentTimeoutMs)
						DisconnectFeed(addr, "host stream timed out");
				}
			}
		}

		return 0;
	}

	const int result = g_pollHook.Original()(backend, edx, first, second);
	CopyRing(addr);

	return result;
}

int __fastcall HookedSyncInput(void* self, void* edx, void* values, int size, int* flags)
{
	const uintptr_t backend = reinterpret_cast<uintptr_t>(self);

	if (IsSynchronizing(backend))
		return g_syncInputHook.Original()(self, edx, values, size, flags);

	if (g_feedOnly && g_abortAfterSync && !g_disconnected)
		DisconnectFeed(backend, "host ended match before sync");

	const int next = ReadInt(backend + GameOffsets::kSpectatorNextFrame);
	InputStore::Slot slot = {};

	if (g_store.Read(next, slot))
		*RingSlot(backend, next) = slot;
	else if (g_feedOnly)
	{
		if (g_disconnected)
		{
			if (flags != nullptr)
				*flags = 1;
			if (values != nullptr && size > 0)
				memset(values, 0, static_cast<size_t>(size));
			return 0;
		}
		return GameOffsets::kGgpoNotReady;
	}

	return g_syncInputHook.Original()(self, edx, values, size, flags);
}

template <typename Fn, typename Handler>
bool Hook(GameHook<Fn>& hook, uintptr_t rva, Handler handler)
{
	if (hook.IsLive())
		return hook.SetEnabled(true);

	if (hook.InstallRva(rva, handler))
		return true;

	LOG("SpectatorStore: %s is not where this game version expects it", hook.Label());
	return false;
}

}

bool SpectatorStore::SetActive(bool active)
{
	if (active == g_active)
		return true;

	if (!active)
	{
		g_pollHook.SetEnabled(false);
		g_syncInputHook.SetEnabled(false);
		g_active = false;
		g_feedOnly = false;
		NetLog::Write("spectator store parked");
		return true;
	}

	g_active = Hook(g_pollHook, GameOffsets::kFnSpectatorPoll, &HookedPoll) &&
		Hook(g_syncInputHook, GameOffsets::kFnSpectatorSyncInput, &HookedSyncInput);

	if (!g_active)
	{
		g_pollHook.SetEnabled(false);
		g_syncInputHook.SetEnabled(false);
	}

	NetLog::Write("spectator store %s", g_active ? "active, the spectator can fall behind past the game's input buffer" :
		"could not hook the spectator session");
	return g_active;
}

bool SpectatorStore::IsActive()
{
	return g_active;
}

void SpectatorStore::Reset()
{
	g_store.Reset();
	g_firstLive = HistoryPlan::kUnknownFrame;
	g_feedOnly = false;
	g_hostEnded = false;
	g_abortAfterSync = false;
	g_disconnected = false;
	g_feedStartedAt = 0;
	g_lastHistoryAt = 0;
	g_hostEndedAt = 0;
	g_abortStartedAt = 0;
}

void SpectatorStore::StartAt(int frame)
{
	g_store.StartAt(frame);
	g_firstLive = HistoryPlan::kUnknownFrame;
}

void SpectatorStore::Hold(bool held)
{
	g_held = held;
}

bool SpectatorStore::IsHeld()
{
	return g_held;
}

void SpectatorStore::SetFeedOnly(bool feedOnly)
{
	g_feedOnly = feedOnly;
	if (feedOnly && g_feedStartedAt == 0)
		g_feedStartedAt = GetTickCount();
}

bool SpectatorStore::IsFeedOnly()
{
	return g_feedOnly;
}

void SpectatorStore::MarkHostEnded()
{
	g_hostEnded = true;
}

void SpectatorStore::StoreHistory(int first, int count, int bytes, const uint8_t* data)
{
	if (first < 0 || count <= 0 || first > INT_MAX - count || bytes <= 0 || data == nullptr ||
		bytes > InputStore::kBodyBytes - static_cast<int>(sizeof(int32_t)))
	{
		return;
	}

	g_lastHistoryAt = GetTickCount();

	for (int i = 0; i < count; ++i)
	{
		InputStore::Slot slot = {};
		slot.frame = first + i;

		memcpy(slot.body, &bytes, sizeof(int32_t));
		memcpy(slot.body + sizeof(int32_t), data + i * bytes, static_cast<size_t>(bytes));

		if (!g_store.Has(slot.frame))
			g_store.Put(slot);
	}
}

int SpectatorStore::Contiguous()
{
	return g_store.Contiguous();
}

int SpectatorStore::FirstLive()
{
	return g_firstLive;
}

int SpectatorStore::ReadyFrom(int next)
{
	return g_store.ReadyFrom(next);
}
