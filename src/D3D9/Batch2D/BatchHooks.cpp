#include "D3D9/Batch2D/BatchHooks.h"

#include "Core/CodeFingerprint.h"
#include "Core/MeasuredCode.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstdio>
#include <cstring>

namespace {

using BatchHooks::Batch;
using BatchHooks::IObserver;

const CodeFingerprint kBatcherCode[] = {
	{ GameOffsets::kFnSpriteBatchFlush, { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x53, 0x56, 0x57, 0x8B, 0x3D }, 11,
		GameOffsets::kSpriteBatcher, { 0x89, 0x7D, 0xF8 }, 3 },
	{ GameOffsets::kFnSpriteBatchAppend, { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C, 0x8B, 0x45, 0x18, 0x53, 0x56, 0x57 }, 12,
		0, {}, 0 },
};

using FlushFn = void(__cdecl*)();
using AppendFn = void(__fastcall*)(void* stream, void* edx, void* owner, const void* vertices, int count,
	const uint16_t* indices, int indexCount, int primitives);

constexpr int kMostObservers = 4;
constexpr uint32_t kMostVertexBytes = 512 * 1024;
constexpr uint32_t kMostIndices = 64 * 1024;

struct Watcher
{
	IObserver* observer;
	bool wantsGeometry;
};

struct Capture
{
	uint8_t vertices[kMostVertexBytes];
	uint16_t indices[kMostIndices];
	uint32_t vertexBytes;
	uint32_t indexCount;
	uint32_t stride;
	bool overflowed;
};

GameHook<FlushFn> g_flushHook("Sprite batch flush");
GameHook<AppendFn> g_appendHook("Sprite batch append");

Watcher g_watchers[kMostObservers] = {};
int g_watcherCount = 0;
Capture* g_capture = nullptr;
bool g_installed = false;

bool WantsGeometry()
{
	for (int index = 0; index < g_watcherCount; ++index)
	{
		if (g_watchers[index].wantsGeometry)
			return true;
	}

	return false;
}

void ForgetGeometry()
{
	g_capture->vertexBytes = 0;
	g_capture->indexCount = 0;
	g_capture->overflowed = false;
}

void Keep(void* stream, const void* vertices, int count, const uint16_t* indices, int indexCount)
{
	if (stream != SpriteBatcher::CurrentStream())
		return;

	uint32_t stride = 0;
	if (!SpriteBatcher::ReadStreamStride(stream, stride) || count < 0 || indexCount < 0)
	{
		g_capture->overflowed = true;
		return;
	}

	const uint32_t bytes = stride * static_cast<uint32_t>(count);
	const bool fits = g_capture->vertexBytes + bytes <= kMostVertexBytes &&
		g_capture->indexCount + static_cast<uint32_t>(indexCount) <= kMostIndices;
	if (!fits || vertices == nullptr || indices == nullptr)
	{
		g_capture->overflowed = true;
		return;
	}

	memcpy(g_capture->vertices + g_capture->vertexBytes, vertices, bytes);
	memcpy(g_capture->indices + g_capture->indexCount, indices, indexCount * sizeof(uint16_t));
	g_capture->vertexBytes += bytes;
	g_capture->indexCount += static_cast<uint32_t>(indexCount);
	g_capture->stride = stride;
}

void __fastcall HookedAppend(void* stream, void* edx, void* owner, const void* vertices, int count, const uint16_t* indices,
	int indexCount, int primitives)
{
	Keep(stream, vertices, count, indices, indexCount);
	g_appendHook.Original()(stream, edx, owner, vertices, count, indices, indexCount, primitives);
}

Batch CurrentBatch()
{
	Batch batch = {};

	if (!SpriteBatcher::ReadCurrent(batch.state, batch.primitives))
		return batch;

	Batch2D::StreamCounts counts = {};
	const bool counted = SpriteBatcher::ReadStreamCounts(SpriteBatcher::CurrentStream(), counts);
	const Batch2D::CapturedGeometry captured = { g_capture->vertexBytes, g_capture->stride, g_capture->indexCount };
	const bool whole = counted && !g_capture->overflowed && Batch2D::CaptureMatchesStream(captured, counts);

	batch.geometry = { g_capture->vertices, g_capture->vertexBytes, g_capture->stride, g_capture->indices,
		g_capture->indexCount, whole };
	return batch;
}

void __cdecl HookedFlush()
{
	const Batch batch = CurrentBatch();

	for (int index = 0; index < g_watcherCount; ++index)
		g_watchers[index].observer->BeforeFlush(batch);

	g_flushHook.Original()();

	for (int index = 0; index < g_watcherCount; ++index)
		g_watchers[index].observer->AfterFlush(batch);

	ForgetGeometry();
}

void UpdateHooks()
{
	const bool geometry = WantsGeometry();

	if (geometry)
		ForgetGeometry();

	g_appendHook.SetEnabled(geometry);
	g_flushHook.SetEnabled(g_watcherCount > 0);
}

}

bool BatchHooks::Install(char* status, size_t capacity)
{
	if (g_installed)
		return true;

	const int mismatch = MeasuredCode::FirstMismatch(kBatcherCode);
	if (mismatch != MeasuredCode::kAllMatch)
	{
		sprintf_s(status, capacity, "rva 0x%x is not the measured 1.43 code", static_cast<unsigned>(kBatcherCode[mismatch].siteRva));
		return false;
	}

	g_capture = new Capture();

	if (!g_flushHook.CreateRva(GameOffsets::kFnSpriteBatchFlush, &HookedFlush) ||
		!g_appendHook.CreateRva(GameOffsets::kFnSpriteBatchAppend, &HookedAppend))
	{
		sprintf_s(status, capacity, "the sprite batcher hooks failed");
		return false;
	}

	g_installed = true;
	return true;
}

bool BatchHooks::AddObserver(IObserver* observer, bool wantsGeometry)
{
	for (int index = 0; index < g_watcherCount; ++index)
	{
		if (g_watchers[index].observer == observer)
			return true;
	}

	if (!g_installed || g_watcherCount >= kMostObservers)
		return false;

	g_watchers[g_watcherCount++] = { observer, wantsGeometry };
	UpdateHooks();
	return true;
}

void BatchHooks::RemoveObserver(IObserver* observer)
{
	for (int index = 0; index < g_watcherCount; ++index)
	{
		if (g_watchers[index].observer != observer)
			continue;

		g_watchers[index] = g_watchers[--g_watcherCount];
		UpdateHooks();
		return;
	}
}
