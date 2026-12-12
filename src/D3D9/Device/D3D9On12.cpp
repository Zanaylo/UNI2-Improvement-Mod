#include "D3D9/Device/D3D9On12.h"

#include "Core/Config/ConfigBoot.h"
#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/logger.h"
#include "D3D9/Device/PipelineCapture.h"
#include "D3D9/Device/RendererChoice.h"
#include "D3D9/Device12/Direct3D12FrontEnd.h"

#include <d3d12.h>
#include <d3d9.h>
#include <d3d9on12.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char* kSection = "Video";
constexpr const char* kKey = "Renderer";
constexpr D3D_FEATURE_LEVEL kFeatureLevel = D3D_FEATURE_LEVEL_11_0;

using D3D12CreateDevice_t = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
using D3D12GetDebugInterface_t = HRESULT(WINAPI*)(REFIID, void**);

constexpr const char* kDebugVariable = "UNI2_IM_D3D12_DEBUG";
constexpr UINT64 kDebugMessagesPerCall = 20;
constexpr int kDebugMessagesLogged = 200;

bool g_read = false;
RendererChoice::Renderer g_renderer = RendererChoice::Renderer_D3D9;
RendererChoice::Renderer g_chosen = RendererChoice::Renderer_D3D9;
ID3D12Device* g_device = nullptr;
ID3D12CommandQueue* g_queue = nullptr;
ID3D12InfoQueue* g_infoQueue = nullptr;
SRWLOCK g_debugLock = SRWLOCK_INIT;
std::atomic<int> g_debugMessagesLogged{ 0 };
SRWLOCK g_moduleLock = SRWLOCK_INIT;
struct CachedModule
{
	std::string name;
	HMODULE handle;
};
std::vector<CachedModule> g_modules;
bool g_running = false;
bool g_native = false;
char g_status[256] = "off";

void Read()
{
	if (g_read)
		return;

	ConfigBoot::Prepare();

	char raw[32] = {};
	Ini::GetString(kSection, kKey, RendererChoice::Name(RendererChoice::Renderer_D3D9), raw, sizeof(raw),
		Settings::GetIniPath().c_str());

	g_renderer = RendererChoice::Parse(raw);
	g_chosen = g_renderer;
	g_read = true;
}

HMODULE SystemModule(const char* name)
{
	if (name == nullptr)
		return nullptr;

	AcquireSRWLockShared(&g_moduleLock);
	for (const CachedModule& entry : g_modules)
	{
		if (_stricmp(entry.name.c_str(), name) == 0)
		{
			const HMODULE cached = entry.handle;
			ReleaseSRWLockShared(&g_moduleLock);
			return cached;
		}
	}
	ReleaseSRWLockShared(&g_moduleLock);

	char path[MAX_PATH] = {};
	const UINT length = GetSystemDirectoryA(path, MAX_PATH);

	if (length == 0 || length >= MAX_PATH)
		return nullptr;

	const HMODULE loaded = LoadLibraryA((std::string(path) + "\\" + name).c_str());
	if (loaded == nullptr)
		return nullptr;

	AcquireSRWLockExclusive(&g_moduleLock);
	bool found = false;
	for (const CachedModule& entry : g_modules)
	{
		if (_stricmp(entry.name.c_str(), name) == 0)
		{
			found = true;
			break;
		}
	}
	if (!found)
		g_modules.push_back({ name, loaded });
	else
		FreeLibrary(loaded);
	ReleaseSRWLockExclusive(&g_moduleLock);
	return loaded;
}

void Fail(const char* what, HRESULT result)
{
	sprintf_s(g_status, "%s (0x%08lx), so the game uses the normal Direct3D 9", what,
		static_cast<unsigned long>(result));
	LOG("[D3D9On12] %s", g_status);

	if (g_infoQueue != nullptr)
		g_infoQueue->Release();

	if (g_queue != nullptr)
		g_queue->Release();

	if (g_device != nullptr)
		g_device->Release();

	g_infoQueue = nullptr;
	g_queue = nullptr;
	g_device = nullptr;
}

bool DebugLayerAsked()
{
	char value[8] = {};
	return GetEnvironmentVariableA(kDebugVariable, value, sizeof(value)) > 0 && value[0] == '1';
}

void EnableDebugLayer(HMODULE d3d12)
{
	const auto getDebug = reinterpret_cast<D3D12GetDebugInterface_t>(GetProcAddress(d3d12, "D3D12GetDebugInterface"));
	ID3D12Debug* debug = nullptr;
	const HRESULT result = getDebug == nullptr ? E_NOINTERFACE
		: getDebug(__uuidof(ID3D12Debug), reinterpret_cast<void**>(&debug));

	LOG("[D3D9On12] D3D12 debug layer asked for by %s: 0x%08lx", kDebugVariable, static_cast<unsigned long>(result));

	if (debug == nullptr)
		return;

	debug->EnableDebugLayer();
	debug->Release();
}

bool CreateDeviceAndQueue()
{
	const HMODULE d3d12 = SystemModule("d3d12.dll");
	const auto create = d3d12 == nullptr ? nullptr
		: reinterpret_cast<D3D12CreateDevice_t>(GetProcAddress(d3d12, "D3D12CreateDevice"));

	if (create == nullptr)
	{
		Fail("d3d12.dll or D3D12CreateDevice is missing", E_NOINTERFACE);
		return false;
	}

	if (DebugLayerAsked())
		EnableDebugLayer(d3d12);

	HRESULT result = create(nullptr, kFeatureLevel, __uuidof(ID3D12Device), reinterpret_cast<void**>(&g_device));

	if (FAILED(result))
	{
		Fail("D3D12CreateDevice failed", result);
		return false;
	}

	PipelineCapture::Install(g_device);

	D3D12_COMMAND_QUEUE_DESC queueDesc = {};
	queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;

	result = g_device->CreateCommandQueue(&queueDesc, __uuidof(ID3D12CommandQueue),
		reinterpret_cast<void**>(&g_queue));

	if (FAILED(result))
	{
		Fail("CreateCommandQueue failed", result);
		return false;
	}

	g_device->QueryInterface(__uuidof(ID3D12InfoQueue), reinterpret_cast<void**>(&g_infoQueue));
	return true;
}

}

bool D3D9On12::IsEnabled()
{
	Read();
	return RendererChoice::UsesD3D9On12(g_renderer);
}

bool D3D9On12::PresentsItself()
{
	return g_running && RendererChoice::PresentsItself(g_renderer);
}

RendererChoice::Renderer D3D9On12::Chosen()
{
	Read();
	return g_chosen;
}

void D3D9On12::Choose(RendererChoice::Renderer renderer)
{
	Read();

	if (renderer == g_chosen)
		return;

	g_chosen = renderer;
	Settings::SaveString(kSection, kKey, RendererChoice::Name(renderer));
	LOG("[D3D9On12] renderer %s chosen for the next start", RendererChoice::Name(renderer));
}

IDirect3D9* D3D9On12::Create(UINT sdkVersion)
{
	if (!IsEnabled())
		return nullptr;

	// Return a fresh front-end for secondary callers (e.g. DirectShow) so system d3d9.dll + driver stay out of 32-bit VA.
	if (g_running)
		return g_native && g_device != nullptr ? Device12::CreateFrontEnd(g_device) : nullptr;

	if (g_renderer == RendererChoice::Renderer_D3D12)
	{
		if (!CreateDeviceAndQueue())
			return nullptr;

		IDirect3D9* const d3d9 = Device12::CreateFrontEnd(g_device);
		if (d3d9 == nullptr)
		{
			Fail("the native Direct3D 12 front-end could not be created", E_FAIL);
			return nullptr;
		}

		g_running = true;
		g_native = true;
		sprintf_s(g_status, "Running: native Direct3D 12 (D3D9On12 retired)");
		LOG("[D3D9On12] %s (device 0x%p, queue 0x%p, sdk %u)", g_status, static_cast<void*>(g_device),
			static_cast<void*>(g_queue), sdkVersion);
		return d3d9;
	}

	const HMODULE runtime = SystemModule("d3d9.dll");
	const auto create = runtime == nullptr ? nullptr
		: reinterpret_cast<PFN_Direct3DCreate9On12>(GetProcAddress(runtime, "Direct3DCreate9On12"));

	if (create == nullptr)
	{
		Fail("the system's d3d9.dll has no Direct3DCreate9On12", E_NOINTERFACE);
		return nullptr;
	}

	if (!CreateDeviceAndQueue())
		return nullptr;

	D3D9ON12_ARGS args = {};
	args.Enable9On12 = TRUE;
	args.pD3D12Device = g_device;
	args.ppD3D12Queues[0] = g_queue;
	args.NumQueues = 1;

	IDirect3D9* const d3d9 = create(sdkVersion, &args, 1);

	if (d3d9 == nullptr)
	{
		Fail("Direct3DCreate9On12 returned nothing", E_FAIL);
		return nullptr;
	}

	g_running = true;
	g_native = false;
	sprintf_s(g_status, "Running: the game draws through D3D9On12 on the mod's Direct3D 12 device");
	LOG("[D3D9On12] %s (device 0x%p, queue 0x%p, sdk %u)", g_status, static_cast<void*>(g_device),
		static_cast<void*>(g_queue), sdkVersion);

	return d3d9;
}

void D3D9On12::OnDeviceCreated(IDirect3DDevice9* device)
{
	if (!g_running || device == nullptr)
		return;

	if (g_native)
	{
		LOG("[D3D9On12] the game's device is the mod's native Direct3D 12 front-end on device 0x%p (no D3D9On12)",
			static_cast<void*>(g_device));
		return;
	}

	IDirect3DDevice9On12* on12 = nullptr;
	const HRESULT result = device->QueryInterface(__uuidof(IDirect3DDevice9On12), reinterpret_cast<void**>(&on12));

	if (FAILED(result) || on12 == nullptr)
	{
		LOG("[D3D9On12] the game's device does not answer IDirect3DDevice9On12 (0x%08lx)",
			static_cast<unsigned long>(result));
		return;
	}

	ID3D12Device* underlying = nullptr;
	on12->GetD3D12Device(__uuidof(ID3D12Device), reinterpret_cast<void**>(&underlying));

	LOG("[D3D9On12] the game's device is a D3D9On12 device on %s D3D12 device (0x%p)",
		underlying == g_device ? "the mod's" : "another", static_cast<void*>(underlying));

	if (underlying != nullptr)
		underlying->Release();

	on12->Release();
}

HMODULE D3D9On12::LoadSystemModule(const char* name)
{
	return SystemModule(name);
}

bool D3D9On12::IsRunning()
{
	return g_running;
}

bool D3D9On12::IsNative()
{
	return g_running && g_native;
}

const char* D3D9On12::StatusText()
{
	return g_status;
}

ID3D12Device* D3D9On12::Device()
{
	return g_device;
}

ID3D12CommandQueue* D3D9On12::Queue()
{
	return g_queue;
}

void D3D9On12::LogDebugMessages()
{
	if (g_infoQueue == nullptr || g_debugMessagesLogged.load(std::memory_order_relaxed) >= kDebugMessagesLogged)
		return;

	AcquireSRWLockExclusive(&g_debugLock);
	const UINT64 stored = g_infoQueue->GetNumStoredMessages();
	const UINT64 count = stored < kDebugMessagesPerCall ? stored : kDebugMessagesPerCall;

	for (UINT64 index = 0; index < count && g_debugMessagesLogged.load(std::memory_order_relaxed) < kDebugMessagesLogged; ++index)
	{
		SIZE_T length = 0;
		g_infoQueue->GetMessage(index, nullptr, &length);
		if (length == 0)
			continue;

		std::string buffer(length, '\0');
		auto* const message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());

		if (FAILED(g_infoQueue->GetMessage(index, message, &length)) || message->Severity > D3D12_MESSAGE_SEVERITY_ERROR)
			continue;

		LOG("[D3D9On12] debug layer, severity %d: %.*s", static_cast<int>(message->Severity),
			static_cast<int>(message->DescriptionByteLength), message->pDescription);
		g_debugMessagesLogged.fetch_add(1, std::memory_order_relaxed);
	}

	g_infoQueue->ClearStoredMessages();
	ReleaseSRWLockExclusive(&g_debugLock);
}
