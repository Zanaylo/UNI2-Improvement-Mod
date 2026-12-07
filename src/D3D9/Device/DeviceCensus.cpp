#include "D3D9/Device/DeviceCensus.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Device/AddressSpace.h"
#include "D3D9/Device/DeviceCensusTable.h"
#include "D3D9/Device/DeviceMethods.h"
#include "Game/Engine/SceneWatch.h"

#include <Windows.h>
#include <Psapi.h>

#include <cstdio>
#include <cstring>
#include <mutex>

namespace {

using DeviceCensusTable::Caller;

constexpr size_t kThunkBytes = 32;
constexpr uint8_t kPushAll = 0x60;
constexpr const char* kReportFile = "d3d9-census.txt";

DeviceCensusTable::Table g_table;
DeviceCensusTable::CallerRanges g_ranges = {};

uint8_t* g_thunks = nullptr;
void** g_vtable = nullptr;
IDirect3DDevice9* g_device = nullptr;
void* g_originals[DeviceMethods::kCount] = {};
volatile LONG g_recording = 0;
volatile LONG g_rewrites = 0;
std::mutex g_installLock;

void __cdecl Record(uint32_t method, const uint32_t* frame)
{
	if (g_recording == 0)
		return;

	const Caller caller = DeviceCensusTable::Classify(g_ranges, frame[0]);

	if (method == DeviceMethods::kPresent && caller == DeviceCensusTable::Caller_Game)
	{
		g_table.EnterScene(SceneWatch::Current());
		g_table.CountFrame();
	}

	g_table.Count(static_cast<int>(method), caller);
	g_table.CountValue(static_cast<int>(method), caller, frame + 2);
}

DeviceCensusTable::Range RangeOf(HMODULE module)
{
	MODULEINFO info = {};

	if (module == nullptr || !GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info)))
		return {};

	const uintptr_t start = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
	return { start, start + info.SizeOfImage };
}

void Put32(uint8_t*& at, uint32_t value)
{
	memcpy(at, &value, sizeof(value));
	at += sizeof(value);
}

void WriteThunk(uint8_t* thunk, uint32_t method)
{
	static const uint8_t kSaveAndPointAtFrame[] = { kPushAll, 0x8D, 0x44, 0x24, 0x20, 0x50 };

	uint8_t* at = thunk;
	memcpy(at, kSaveAndPointAtFrame, sizeof(kSaveAndPointAtFrame));
	at += sizeof(kSaveAndPointAtFrame);

	*at++ = 0x68;
	Put32(at, method);

	*at++ = 0xE8;
	const uintptr_t next = reinterpret_cast<uintptr_t>(at) + sizeof(uint32_t);
	Put32(at, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Record) - next));

	static const uint8_t kDropArgsAndRestore[] = { 0x83, 0xC4, 0x08, 0x61, 0xFF, 0x25 };
	memcpy(at, kDropArgsAndRestore, sizeof(kDropArgsAndRestore));
	at += sizeof(kDropArgsAndRestore);

	Put32(at, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_originals[method])));
}

uint8_t* ThunkOf(int method)
{
	return g_thunks + method * kThunkBytes;
}

bool AllEntriesAreThunks()
{
	for (int method = 0; method < DeviceMethods::kCount; ++method)
	{
		if (g_vtable[method] != ThunkOf(method))
			return false;
	}

	return true;
}

bool PatchVtable()
{
	g_vtable = *reinterpret_cast<void***>(g_device);

	DWORD oldProtect = 0;

	if (!VirtualProtect(g_vtable, sizeof(void*) * DeviceMethods::kCount, PAGE_READWRITE, &oldProtect))
		return false;

	for (int method = 0; method < DeviceMethods::kCount; ++method)
	{
		void* const entry = g_vtable[method];

		if (entry == ThunkOf(method))
			continue;

		InterlockedExchangePointer(&g_originals[method], entry);
		g_vtable[method] = ThunkOf(method);
	}

	VirtualProtect(g_vtable, sizeof(void*) * DeviceMethods::kCount, oldProtect, &oldProtect);
	return true;
}

void UnpatchVtable()
{
	DWORD oldProtect = 0;

	if (!VirtualProtect(g_vtable, sizeof(void*) * DeviceMethods::kCount, PAGE_READWRITE, &oldProtect))
		return;

	for (int method = 0; method < DeviceMethods::kCount; ++method)
	{
		const uint8_t* const thunk = ThunkOf(method);

		if (g_vtable[method] == thunk && thunk[0] == kPushAll)
			g_vtable[method] = g_originals[method];
	}

	VirtualProtect(g_vtable, sizeof(void*) * DeviceMethods::kCount, oldProtect, &oldProtect);
}

bool Install(IDirect3DDevice9* device)
{
	g_device = device;

	if (g_thunks != nullptr)
		return true;

	g_thunks = static_cast<uint8_t*>(VirtualAlloc(nullptr, kThunkBytes * DeviceMethods::kCount,
		MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));

	if (g_thunks == nullptr)
		return false;

	for (int method = 0; method < DeviceMethods::kCount; ++method)
		WriteThunk(ThunkOf(method), static_cast<uint32_t>(method));

	FlushInstructionCache(GetCurrentProcess(), g_thunks, kThunkBytes * DeviceMethods::kCount);

	g_ranges.game = RangeOf(GetModuleHandleA(nullptr));
	g_ranges.d3dx = RangeOf(GetModuleHandleA("d3dx9_42.dll"));
	g_ranges.mod = RangeOf(GetModModuleHandle());
	return true;
}

std::string VtableState()
{
	if (g_vtable == nullptr)
		return "vtable: not patched\n";

	char text[128] = {};
	sprintf_s(text, "vtable: 0x%p, rewritten by the runtime %ld time(s) while recording\n",
		static_cast<void*>(*reinterpret_cast<void***>(g_device)), g_rewrites);

	return text;
}
}

bool DeviceCensus::Start(IDirect3DDevice9* device)
{
	if (device == nullptr)
		return false;

	std::lock_guard<std::mutex> lock(g_installLock);

	if (!Install(device))
		return false;

	InterlockedExchange(&g_recording, 0);
	g_table.Reset();
	InterlockedExchange(&g_rewrites, 0);

	if (!PatchVtable())
		return false;

	InterlockedExchange(&g_recording, 1);
	LOG("[DeviceCensus] recording %d device methods", DeviceMethods::kCount);
	return true;
}

void DeviceCensus::Stop()
{
	std::lock_guard<std::mutex> lock(g_installLock);

	InterlockedExchange(&g_recording, 0);

	if (g_vtable != nullptr)
		UnpatchVtable();
}

void DeviceCensus::OnFrame()
{
	if (g_recording == 0 || AllEntriesAreThunks())
		return;

	std::lock_guard<std::mutex> lock(g_installLock);

	if (PatchVtable())
		InterlockedIncrement(&g_rewrites);
}

std::string DeviceCensus::Report()
{
	const std::string path = GetModRootPath(kReportFile);
	const std::string text = g_table.Report() + AddressSpace::Describe(AddressSpace::Walk()) + "\n" +
		VtableState();

	FILE* file = nullptr;

	if (fopen_s(&file, path.c_str(), "wb") != 0 || file == nullptr)
		return "error could not write " + path;

	fwrite(text.data(), 1, text.size(), file);
	fclose(file);

	return "ok " + path;
}
