#include "Game/Engine/AsyncCgFree.h"

#include "Core/Boot/Compat.h"
#include "Core/CodeFingerprint.h"
#include "Core/Config/interfaces.h"
#include "Core/MeasuredCode.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kSlotCount = 0xbb8;
constexpr size_t kBufferArrayOffset = 0x65e8;
constexpr size_t kSizeArrayOffset = 0x3708;
constexpr size_t kLoadedFlagOffset = 0x3704;
constexpr size_t kResourceArrayOffset = 0x94c8;
constexpr size_t kResourceStride = 0x10;
constexpr size_t kResourcePtrAOffset = 0x04;
constexpr size_t kResourcePtrBOffset = 0x08;

constexpr int kQueueCapacity = 32768;
constexpr int kQueueMask = kQueueCapacity - 1;
constexpr int kWorkerBatch = 256;

const CodeFingerprint kCgFreeCode[] = {
	{ GameOffsets::kSiteCgFreeBuffersImport, { 0x8B, 0x1D }, 2, GameOffsets::kFreeImport, {}, 0 },
	{ GameOffsets::kSiteCgFreeResourcesImport, { 0x8B, 0x0D }, 2, GameOffsets::kFreeImport, {}, 0 },
};

using FreeFn = void(__cdecl*)(void*);
using CgFreeFn = void(__fastcall*)(void*, void*);

GameHook<CgFreeFn> g_freeBuffersHook("CgFreeBuffers");
GameHook<CgFreeFn> g_freeResourcesHook("CgFreeResources");

FreeFn g_gameFree = nullptr;
SRWLOCK g_queueLock = SRWLOCK_INIT;
void* g_queue[kQueueCapacity] = {};
int g_head = 0;
int g_tail = 0;
int g_queued = 0;

HANDLE g_wake = nullptr;
HANDLE g_worker = nullptr;
volatile LONG g_stopping = 0;
volatile LONG g_offloadedCount = 0;
volatile LONG g_syncFallbackCount = 0;
bool g_installed = false;
char g_status[160] = "not installed";

void EnqueueBatch(void* const* pointers, int count)
{
	if (count <= 0)
		return;

	int pushed = 0;

	AcquireSRWLockExclusive(&g_queueLock);
	while (pushed < count && g_queued < kQueueCapacity)
	{
		g_queue[g_tail] = pointers[pushed++];
		g_tail = (g_tail + 1) & kQueueMask;
		++g_queued;
	}
	ReleaseSRWLockExclusive(&g_queueLock);

	if (pushed > 0)
	{
		InterlockedAdd(&g_offloadedCount, pushed);
		SetEvent(g_wake);
	}

	for (int i = pushed; i < count; ++i)
	{
		g_gameFree(pointers[i]);
		InterlockedIncrement(&g_syncFallbackCount);
	}
}

int PopBatch(void** out, int capacity)
{
	int count = 0;

	AcquireSRWLockExclusive(&g_queueLock);
	while (count < capacity && g_queued > 0)
	{
		out[count++] = g_queue[g_head];
		g_head = (g_head + 1) & kQueueMask;
		--g_queued;
	}
	ReleaseSRWLockExclusive(&g_queueLock);

	return count;
}

DWORD WINAPI Worker(LPVOID)
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

	void* batch[kWorkerBatch] = {};

	while (WaitForSingleObject(g_wake, INFINITE) == WAIT_OBJECT_0)
	{
		for (;;)
		{
			const int count = PopBatch(batch, kWorkerBatch);
			if (count == 0)
				break;

			for (int i = 0; i < count; ++i)
				g_gameFree(batch[i]);
		}

		if (InterlockedCompareExchange(&g_stopping, 0, 0) != 0)
			break;
	}

	return 0;
}

void __fastcall HookedCgFreeBuffers(void* self, void* unused)
{
	if (!g_modVals.asyncCgFree || self == nullptr || g_gameFree == nullptr)
	{
		g_freeBuffersHook.Original()(self, unused);
		return;
	}

	uint8_t* const base = reinterpret_cast<uint8_t*>(self);
	void** const pointers = reinterpret_cast<void**>(base + kBufferArrayOffset);
	void* collected[kSlotCount] = {};
	int count = 0;

	for (int i = 0; i < kSlotCount; ++i)
	{
		if (pointers[i] != nullptr)
			collected[count++] = pointers[i];
	}

	std::memset(pointers, 0, sizeof(void*) * kSlotCount);
	std::memset(base + kSizeArrayOffset, 0, sizeof(uint32_t) * kSlotCount);
	base[kLoadedFlagOffset] = 0;

	EnqueueBatch(collected, count);
}

void __fastcall HookedCgFreeResources(void* self, void* unused)
{
	if (g_modVals.asyncCgFree && self != nullptr && g_gameFree != nullptr)
	{
		uint8_t* const entryBase = reinterpret_cast<uint8_t*>(self) + kResourceArrayOffset;
		void* collected[kWorkerBatch] = {};
		int count = 0;

		for (int i = 0; i < kSlotCount; ++i)
		{
			uint8_t* const entry = entryBase + static_cast<size_t>(i) * kResourceStride;
			void** const ptrA = reinterpret_cast<void**>(entry + kResourcePtrAOffset);
			void** const ptrB = reinterpret_cast<void**>(entry + kResourcePtrBOffset);

			if (*ptrA != nullptr)
			{
				collected[count++] = *ptrA;
				*ptrA = nullptr;
				if (count == kWorkerBatch)
				{
					EnqueueBatch(collected, count);
					count = 0;
				}
			}

			if (*ptrB != nullptr)
			{
				collected[count++] = *ptrB;
				*ptrB = nullptr;
				if (count == kWorkerBatch)
				{
					EnqueueBatch(collected, count);
					count = 0;
				}
			}
		}

		EnqueueBatch(collected, count);
	}

	g_freeResourcesHook.Original()(self, unused);
}

bool Refuse(const char* why)
{
	strncpy_s(g_status, why, _TRUNCATE);
	LOG("AsyncCgFree: %s", g_status);
	return false;
}

}

bool AsyncCgFree::Install()
{
	if (g_installed)
		return true;

	if (Compat::SafeMode())
		return Refuse("off in safe mode");

	const int mismatch = MeasuredCode::FirstMismatch(kCgFreeCode);
	if (mismatch != MeasuredCode::kAllMatch)
		return Refuse("game code does not match measured build");

	void* freeAddress = nullptr;
	if (!TryReadMemory(&freeAddress, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFreeImport)),
			sizeof(freeAddress)) || freeAddress == nullptr)
	{
		return Refuse("could not resolve game CRT free");
	}

	g_gameFree = reinterpret_cast<FreeFn>(freeAddress);
	g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (g_wake == nullptr)
		return Refuse("could not create worker wake event");

	g_worker = CreateThread(nullptr, 0, &Worker, nullptr, 0, nullptr);
	if (g_worker == nullptr)
	{
		CloseHandle(g_wake);
		g_wake = nullptr;
		return Refuse("could not start worker thread");
	}

	if (!g_freeBuffersHook.InstallRva(GameOffsets::kFnCgFreeBuffers, &HookedCgFreeBuffers) ||
		!g_freeResourcesHook.InstallRva(GameOffsets::kFnCgFreeResources, &HookedCgFreeResources))
	{
		Shutdown();
		return Refuse("could not hook CG teardown routines");
	}

	g_installed = true;
	strncpy_s(g_status, "on", _TRUNCATE);
	LOG("AsyncCgFree: offloaded CG buffer frees to background worker");
	return true;
}

void AsyncCgFree::Shutdown()
{
	InterlockedExchange(&g_stopping, 1);

	if (g_wake != nullptr)
		SetEvent(g_wake);

	if (g_worker != nullptr)
	{
		WaitForSingleObject(g_worker, 1000);
		CloseHandle(g_worker);
		g_worker = nullptr;
	}

	if (g_wake != nullptr)
	{
		CloseHandle(g_wake);
		g_wake = nullptr;
	}
}

const char* AsyncCgFree::StatusText()
{
	if (!g_installed)
		return g_status;

	sprintf_s(g_status, "on: %ld buffers freed in background", static_cast<long>(g_offloadedCount));
	return g_status;
}
