#include "Game/Audio/SoundStatusCache.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Audio/SoundVolumeBackground.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <Windows.h>
#include <mmreg.h>
#include <dsound.h>

#include <cstdint>
#include <cstdio>

namespace {

constexpr int kPlayIndex = 12;
constexpr int kSetCurrentPositionIndex = 13;
constexpr int kStopIndex = 18;
constexpr int kTableCapacity = 2048;
constexpr int kTableMask = kTableCapacity - 1;
constexpr int kMaxProbes = 64;
constexpr double kEndBoundaryMarginMs = 40.0;

IDirectSoundBuffer* const kTombstone = reinterpret_cast<IDirectSoundBuffer*>(static_cast<uintptr_t>(1));

enum BufferState : uint8_t
{
	State_Unknown = 0,
	State_Stopped = 1,
	State_Playing = 2,
	State_Looping = 3,
};

struct Entry
{
	IDirectSoundBuffer* buffer;
	int64_t endTicks;
	uint32_t bufferBytes;
	uint32_t avgBytesPerSec;
	uint32_t positionBytes;
	uint8_t state;
};

using Play_t = HRESULT(STDMETHODCALLTYPE*)(IDirectSoundBuffer*, DWORD, DWORD, DWORD);
using SetCurrentPosition_t = HRESULT(STDMETHODCALLTYPE*)(IDirectSoundBuffer*, DWORD);
using Stop_t = HRESULT(STDMETHODCALLTYPE*)(IDirectSoundBuffer*);
using IsPlaying_t = int(__fastcall*)(void*, void*);

GameHook<Play_t> g_playHook("IDirectSoundBuffer::Play");
GameHook<SetCurrentPosition_t> g_setPositionHook("IDirectSoundBuffer::SetCurrentPosition");
GameHook<Stop_t> g_stopHook("IDirectSoundBuffer::Stop");
GameHook<IsPlaying_t> g_isPlayingHook("SoundBufferIsPlaying");

SRWLOCK g_lock = SRWLOCK_INIT;
Entry g_table[kTableCapacity] = {};
int g_occupied = 0;

volatile LONG g_cacheHits = 0;
volatile LONG g_kernelFallbacks = 0;
bool g_installed = false;
char g_status[160] = "not installed";

int64_t Frequency()
{
	static const int64_t frequency = []
	{
		LARGE_INTEGER value = {};
		QueryPerformanceFrequency(&value);
		return value.QuadPart;
	}();

	return frequency;
}

int64_t Now()
{
	LARGE_INTEGER value = {};
	QueryPerformanceCounter(&value);
	return value.QuadPart;
}

int64_t EndMarginTicks()
{
	static const int64_t margin = static_cast<int64_t>(Frequency() * kEndBoundaryMarginMs / 1000.0);
	return margin;
}

int Hash(const void* pointer)
{
	uintptr_t value = reinterpret_cast<uintptr_t>(pointer);
	value ^= value >> 16;
	value *= 0x45d9f3bu;
	value ^= value >> 16;
	return static_cast<int>(value) & kTableMask;
}

void ClearTableLocked()
{
	for (Entry& entry : g_table)
		entry = {};

	g_occupied = 0;
}

int FindLocked(IDirectSoundBuffer* buffer)
{
	const int start = Hash(buffer);

	for (int probe = 0; probe < kMaxProbes; ++probe)
	{
		const int slot = (start + probe) & kTableMask;
		IDirectSoundBuffer* const candidate = g_table[slot].buffer;

		if (candidate == buffer)
			return slot;

		if (candidate == nullptr)
			return -1;
	}

	return -1;
}

Entry* FindOrInsertLocked(IDirectSoundBuffer* buffer)
{
	if (g_occupied >= kTableCapacity * 3 / 4)
		ClearTableLocked();

	const int start = Hash(buffer);
	int firstTombstone = -1;

	for (int probe = 0; probe < kMaxProbes; ++probe)
	{
		const int slot = (start + probe) & kTableMask;
		IDirectSoundBuffer* const candidate = g_table[slot].buffer;

		if (candidate == buffer)
			return &g_table[slot];

		if (candidate == kTombstone)
		{
			if (firstTombstone < 0)
				firstTombstone = slot;
			continue;
		}

		if (candidate == nullptr)
		{
			const int target = firstTombstone >= 0 ? firstTombstone : slot;
			if (firstTombstone < 0)
				++g_occupied;

			g_table[target] = {};
			g_table[target].buffer = buffer;
			return &g_table[target];
		}
	}

	if (firstTombstone >= 0)
	{
		g_table[firstTombstone] = {};
		g_table[firstTombstone].buffer = buffer;
		return &g_table[firstTombstone];
	}

	return nullptr;
}

void ReadBufferMetadata(IDirectSoundBuffer* buffer, uint32_t& outBytes, uint32_t& outAvgBytesPerSec)
{
	DSBCAPS caps = {};
	caps.dwSize = sizeof(caps);

	if (FAILED(buffer->GetCaps(&caps)) || caps.dwBufferBytes == 0)
		return;

	WAVEFORMATEX format = {};
	DWORD written = 0;

	if (FAILED(buffer->GetFormat(&format, sizeof(format), &written)) || format.nAvgBytesPerSec == 0)
		return;

	outBytes = caps.dwBufferBytes;
	outAvgBytesPerSec = format.nAvgBytesPerSec;
}

int64_t RemainingTicks(uint32_t bufferBytes, uint32_t positionBytes, uint32_t avgBytesPerSec)
{
	if (avgBytesPerSec == 0 || positionBytes >= bufferBytes)
		return 0;

	const uint64_t remaining = static_cast<uint64_t>(bufferBytes - positionBytes);
	return static_cast<int64_t>(remaining * static_cast<uint64_t>(Frequency()) / avgBytesPerSec);
}

HRESULT STDMETHODCALLTYPE HookedPlay(IDirectSoundBuffer* buffer, DWORD reserved, DWORD priority, DWORD flags)
{
	const HRESULT result = g_playHook.Original()(buffer, reserved, priority, flags);

	if (!g_modVals.soundStatusCache || FAILED(result) || buffer == nullptr)
		return result;

	const bool looping = (flags & DSBPLAY_LOOPING) != 0;
	uint32_t bufferBytes = 0;
	uint32_t avgBytesPerSec = 0;
	uint32_t positionBytes = 0;

	if (!looping)
	{
		AcquireSRWLockShared(&g_lock);
		const int slot = FindLocked(buffer);
		if (slot >= 0)
		{
			bufferBytes = g_table[slot].bufferBytes;
			avgBytesPerSec = g_table[slot].avgBytesPerSec;
			positionBytes = g_table[slot].positionBytes;
		}
		ReleaseSRWLockShared(&g_lock);

		if (bufferBytes == 0 || avgBytesPerSec == 0)
			ReadBufferMetadata(buffer, bufferBytes, avgBytesPerSec);
	}

	const int64_t now = Now();

	AcquireSRWLockExclusive(&g_lock);
	Entry* const entry = FindOrInsertLocked(buffer);
	if (entry != nullptr)
	{
		if (looping)
		{
			entry->state = State_Looping;
			entry->endTicks = 0;
		}
		else
		{
			if (bufferBytes != 0 && avgBytesPerSec != 0)
			{
				entry->bufferBytes = bufferBytes;
				entry->avgBytesPerSec = avgBytesPerSec;
				entry->endTicks = now + RemainingTicks(bufferBytes, positionBytes, avgBytesPerSec);
				entry->state = State_Playing;
			}
			else
			{
				entry->state = State_Unknown;
				entry->endTicks = 0;
			}
		}

		entry->positionBytes = 0;
	}
	ReleaseSRWLockExclusive(&g_lock);

	return result;
}

HRESULT STDMETHODCALLTYPE HookedStop(IDirectSoundBuffer* buffer)
{
	const HRESULT result = g_stopHook.Original()(buffer);

	if (!g_modVals.soundStatusCache || FAILED(result) || buffer == nullptr)
		return result;

	AcquireSRWLockExclusive(&g_lock);
	Entry* const entry = FindOrInsertLocked(buffer);
	if (entry != nullptr)
	{
		entry->state = State_Stopped;
		entry->endTicks = 0;
		entry->positionBytes = 0;
	}
	ReleaseSRWLockExclusive(&g_lock);

	return result;
}

HRESULT STDMETHODCALLTYPE HookedSetCurrentPosition(IDirectSoundBuffer* buffer, DWORD position)
{
	const HRESULT result = g_setPositionHook.Original()(buffer, position);

	if (!g_modVals.soundStatusCache || FAILED(result) || buffer == nullptr)
		return result;

	const int64_t now = Now();

	AcquireSRWLockExclusive(&g_lock);
	Entry* const entry = FindOrInsertLocked(buffer);
	if (entry != nullptr)
	{
		entry->positionBytes = position;

		if (entry->state == State_Playing && entry->bufferBytes != 0 && entry->avgBytesPerSec != 0)
			entry->endTicks = now + RemainingTicks(entry->bufferBytes, position, entry->avgBytesPerSec);
	}
	ReleaseSRWLockExclusive(&g_lock);

	return result;
}

IDirectSoundBuffer* BufferOfSoundHolder(void* self)
{
	if (self == nullptr)
		return nullptr;

	uint32_t holder = 0;
	if (!TryReadDword(reinterpret_cast<const uint8_t*>(self) + 8, holder) || holder == 0)
		return nullptr;

	uint32_t buffer = 0;
	if (!TryReadDword(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(holder)) + 4, buffer) || buffer == 0)
		return nullptr;

	return reinterpret_cast<IDirectSoundBuffer*>(static_cast<uintptr_t>(buffer));
}

int __fastcall HookedSoundBufferIsPlaying(void* self, void* unused)
{
	if (!g_modVals.soundStatusCache)
		return g_isPlayingHook.Original()(self, unused);

	IDirectSoundBuffer* const buffer = BufferOfSoundHolder(self);
	if (buffer == nullptr)
		return 0;

	uint8_t state = State_Unknown;
	int64_t endTicks = 0;

	AcquireSRWLockShared(&g_lock);
	const int slot = FindLocked(buffer);
	if (slot >= 0)
	{
		state = g_table[slot].state;
		endTicks = g_table[slot].endTicks;
	}
	ReleaseSRWLockShared(&g_lock);

	if (state == State_Stopped)
	{
		InterlockedIncrement(&g_cacheHits);
		return 0;
	}

	if (state == State_Looping)
	{
		InterlockedIncrement(&g_cacheHits);
		return 1;
	}

	if (state == State_Playing && endTicks > 0)
	{
		const int64_t now = Now();
		const int64_t margin = EndMarginTicks();

		if (now + margin < endTicks)
		{
			InterlockedIncrement(&g_cacheHits);
			return 1;
		}

		if (now >= endTicks + margin)
		{
			AcquireSRWLockExclusive(&g_lock);
			const int currentSlot = FindLocked(buffer);
			if (currentSlot >= 0 && g_table[currentSlot].state == State_Playing &&
				g_table[currentSlot].endTicks == endTicks)
			{
				g_table[currentSlot].state = State_Stopped;
				g_table[currentSlot].endTicks = 0;
			}
			ReleaseSRWLockExclusive(&g_lock);

			InterlockedIncrement(&g_cacheHits);
			return 0;
		}
	}

	InterlockedIncrement(&g_kernelFallbacks);
	const int playing = g_isPlayingHook.Original()(self, unused);

	if (playing == 0)
	{
		AcquireSRWLockExclusive(&g_lock);
		Entry* const entry = FindOrInsertLocked(buffer);
		if (entry != nullptr && entry->state != State_Looping)
		{
			entry->state = State_Stopped;
			entry->endTicks = 0;
		}
		ReleaseSRWLockExclusive(&g_lock);
	}

	return playing;
}

bool Refuse(const char* why)
{
	strncpy_s(g_status, why, _TRUNCATE);
	LOG("SoundStatusCache: %s", g_status);
	return false;
}

}

bool SoundStatusCache::Install()
{
	if (g_installed)
		return true;

	const uintptr_t vtableAddress = static_cast<uintptr_t>(SoundVolumeBackground::BufferVtable());
	void** const vtable = reinterpret_cast<void**>(vtableAddress);

	if (vtable == nullptr)
		return Refuse("no DirectSound vtable available");

	if (!g_playHook.Install(vtable[kPlayIndex], &HookedPlay))
		return Refuse("could not hook IDirectSoundBuffer::Play");

	if (!g_setPositionHook.Install(vtable[kSetCurrentPositionIndex], &HookedSetCurrentPosition))
		return Refuse("could not hook IDirectSoundBuffer::SetCurrentPosition");

	if (!g_stopHook.Install(vtable[kStopIndex], &HookedStop))
		return Refuse("could not hook IDirectSoundBuffer::Stop");

	if (!g_isPlayingHook.InstallRva(GameOffsets::kFnSoundBufferIsPlaying, &HookedSoundBufferIsPlaying))
		return Refuse("could not hook SoundBufferIsPlaying");

	g_installed = true;
	strncpy_s(g_status, "on", _TRUNCATE);
	LOG("SoundStatusCache: hooked DirectSound Play/Stop/SetCurrentPosition and IsPlaying");
	return true;
}

void SoundStatusCache::OnBufferDestroyed(IDirectSoundBuffer* buffer)
{
	if (!g_installed || buffer == nullptr)
		return;

	AcquireSRWLockExclusive(&g_lock);
	const int slot = FindLocked(buffer);
	if (slot >= 0)
	{
		g_table[slot] = {};
		g_table[slot].buffer = kTombstone;
	}
	ReleaseSRWLockExclusive(&g_lock);
}

const char* SoundStatusCache::StatusText()
{
	if (!g_installed)
		return g_status;

	if (!g_modVals.soundStatusCache)
		return "off";

	sprintf_s(g_status, "on: %ld cached, %ld checked", static_cast<long>(g_cacheHits),
		static_cast<long>(g_kernelFallbacks));
	return g_status;
}
