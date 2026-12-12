#include "D3D9/Device/D3D9Wrapper.h"

#include "Core/Boot/Compat.h"
#include "Core/Boot/crashdump.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/D3D9Proxy.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Device/DgVoodoo.h"
#include "D3D9/Device/Dxvk.h"
#include "D3D9/Device/ExclusiveSupersample.h"
#include "D3D9/Device/GameCaller.h"
#include "D3D9/Device/PresentTuning.h"
#include "D3D9/Present12/OwnPresenter.h"
#include "Hooks/GameHook.h"
#include "Hooks/HookManager.h"

#include <cstring>
#include <mutex>

#include <MinHook.h>
#include <d3d9.h>

namespace {

constexpr int kCreateDeviceIndex = 16;
constexpr int kPresentIndex = 17;
constexpr DWORD kProbeBehavior = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT;
constexpr const char* kProbeWindowClass = "STATIC";

using Direct3DCreate9_t = IDirect3D9*(WINAPI*)(UINT);
using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
	D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);

GameHook<Direct3DCreate9_t> g_direct3DCreate9Hook("Direct3DCreate9");
GameHook<CreateDevice_t> g_createDeviceHook("IDirect3D9::CreateDevice");

bool g_createDeviceHooked = false;
std::mutex g_createDeviceLock;

IDirect3D9* g_seenD3D9 = nullptr;
volatile LONG g_direct3D9Seen = 0;

constexpr DWORD kInitWaitMs = 15000;

HANDLE g_initFinished = CreateEventA(nullptr, TRUE, FALSE, nullptr);
volatile LONG g_holdUntilInit = 0;

void LogAttempt(const char* what, HRESULT result, UINT adapter, D3DDEVTYPE deviceType,
	DWORD behaviorFlags, const D3DPRESENT_PARAMETERS& parameters)
{
	LOG("CreateDevice %s (0x%08lx): adapter %u, type %d, flags 0x%lx, %ux%u format %d, windowed %d, "
		"multisample %u quality %lu, swap %d, refresh %u, interval 0x%x", what,
		static_cast<unsigned long>(result), adapter, static_cast<int>(deviceType), behaviorFlags,
		parameters.BackBufferWidth, parameters.BackBufferHeight,
		static_cast<int>(parameters.BackBufferFormat), parameters.Windowed,
		static_cast<unsigned>(parameters.MultiSampleType), parameters.MultiSampleQuality,
		static_cast<int>(parameters.SwapEffect), parameters.FullScreen_RefreshRateInHz,
		parameters.PresentationInterval);
}

bool IsTinyProbeRequest(const D3DPRESENT_PARAMETERS* parameters)
{
	return parameters != nullptr &&
		parameters->BackBufferWidth > 0 && parameters->BackBufferWidth < 320 &&
		parameters->BackBufferHeight > 0 && parameters->BackBufferHeight < 240;
}

HRESULT STDMETHODCALLTYPE HookedCreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE deviceType,
	HWND hFocusWindow, DWORD behaviorFlags, D3DPRESENT_PARAMETERS* presentParameters,
	IDirect3DDevice9** ppReturnedDeviceInterface)
{
	if (DeviceHooks::IsInstalled() || (!IS_GAME_CALLER() && IsTinyProbeRequest(presentParameters)))
	{
		const HRESULT secondary = g_createDeviceHook.Original()(self, adapter, deviceType, hFocusWindow,
			behaviorFlags, presentParameters, ppReturnedDeviceInterface);

		LOG("CreateDevice: secondary device left untouched (0x%08lx, device=0x%p, window=0x%p, %ux%u, tracking=0x%p)",
			static_cast<unsigned long>(secondary),
			(ppReturnedDeviceInterface != nullptr) ? static_cast<void*>(*ppReturnedDeviceInterface) : nullptr,
			static_cast<void*>(hFocusWindow),
			presentParameters != nullptr ? presentParameters->BackBufferWidth : 0,
			presentParameters != nullptr ? presentParameters->BackBufferHeight : 0,
			static_cast<void*>(DeviceHooks::GetDevice()));

		return secondary;
	}

	ReclaimCrashHandler();

	D3DPRESENT_PARAMETERS asked = {};
	ExclusiveSupersample::Translation translation = {};

	if (presentParameters != nullptr)
	{
		asked = *presentParameters;
		LogAttempt("asked for by the game", S_OK, adapter, deviceType, behaviorFlags, asked);

		if (!DgVoodoo::IsRunning())
		{
			translation = ExclusiveSupersample::Prepare(*presentParameters);
			PresentTuning::Apply(self, adapter, *presentParameters);
			OwnPresenter::PrepareParameters(*presentParameters);
		}
	}

	HRESULT result = g_createDeviceHook.Original()(self, adapter, deviceType, hFocusWindow, behaviorFlags,
		presentParameters, ppReturnedDeviceInterface);

	if (FAILED(result))
		translation = {};

	if (FAILED(result) && presentParameters != nullptr &&
		memcmp(&asked, presentParameters, sizeof(asked)) != 0)
	{
		LogAttempt("refused the tuned parameters, retrying with the game's originals", result, adapter,
			deviceType, behaviorFlags, *presentParameters);

		*presentParameters = asked;
		result = g_createDeviceHook.Original()(self, adapter, deviceType, hFocusWindow, behaviorFlags,
			presentParameters, ppReturnedDeviceInterface);
	}

	if (FAILED(result) && presentParameters != nullptr)
	{
		LogAttempt("refused the game's parameters", result, adapter, deviceType, behaviorFlags,
			*presentParameters);
	}

	if (FAILED(result) && presentParameters != nullptr &&
		presentParameters->MultiSampleType != D3DMULTISAMPLE_NONE)
	{
		presentParameters->MultiSampleType = D3DMULTISAMPLE_NONE;
		presentParameters->MultiSampleQuality = 0;

		result = g_createDeviceHook.Original()(self, adapter, deviceType, hFocusWindow, behaviorFlags,
			presentParameters, ppReturnedDeviceInterface);

		LogAttempt(SUCCEEDED(result) ? "took the parameters once back buffer multisampling was off"
			: "refused them even without back buffer multisampling", result, adapter, deviceType,
			behaviorFlags, *presentParameters);
	}

	if (SUCCEEDED(result) && ppReturnedDeviceInterface != nullptr && *ppReturnedDeviceInterface != nullptr)
	{
		if (presentParameters != nullptr)
			ExclusiveSupersample::Finish(*ppReturnedDeviceInterface, translation, *presentParameters);

		LOG("CreateDevice succeeded: %ux%u windowed=%d format=%d focusWindow=0x%p",
			presentParameters ? presentParameters->BackBufferWidth : 0,
			presentParameters ? presentParameters->BackBufferHeight : 0,
			presentParameters ? presentParameters->Windowed : -1,
			presentParameters ? presentParameters->BackBufferFormat : 0,
			(void*)hFocusWindow);

		HWND window = hFocusWindow;
		if (window == nullptr && presentParameters != nullptr)
			window = presentParameters->hDeviceWindow;

		D3DPRESENT_PARAMETERS params = {};
		if (presentParameters != nullptr)
			params = *presentParameters;

		D3D9On12::OnDeviceCreated(*ppReturnedDeviceInterface);
		DeviceHooks::Install(*ppReturnedDeviceInterface, params, window);
		if (presentParameters != nullptr)
			OwnPresenter::ShowGameItsFormat(*presentParameters, asked.BackBufferFormat);
	}

	return result;
}

bool HookCreateDeviceFrom(IDirect3D9* d3d9)
{
	std::lock_guard<std::mutex> lock(g_createDeviceLock);

	if (d3d9 == nullptr || g_createDeviceHooked)
		return g_createDeviceHooked;

	if (!HookManager::Initialize())
		return false;

	void** const vtable = *reinterpret_cast<void***>(d3d9);

	if (!g_createDeviceHook.Install(vtable[kCreateDeviceIndex], &HookedCreateDevice))
		return false;

	g_createDeviceHooked = true;
	return true;
}

Direct3DCreate9_t TranslationLayerCreator(HMODULE module, const char* name)
{
	Direct3DCreate9_t creator = reinterpret_cast<Direct3DCreate9_t>(
		GetProcAddress(module, "Direct3DCreate9"));

	if (creator == nullptr)
		LOG("%s has no Direct3DCreate9, so the system's is used", name);

	return creator;
}

Direct3DCreate9_t Creator()
{
	static Direct3DCreate9_t chosen = nullptr;

	if (chosen != nullptr)
		return chosen;

	if (HMODULE module = DgVoodoo::Load())
		chosen = TranslationLayerCreator(module, "dgVoodoo's D3D9.dll");

	if (chosen == nullptr)
	{
		if (HMODULE module = Dxvk::Load())
			chosen = TranslationLayerCreator(module, "DXVK's d3d9.dll");
	}

	return chosen != nullptr ? chosen : g_direct3DCreate9Hook.Original();
}

bool RuntimeIsTheSystems(char* path, DWORD size)
{
	const HMODULE runtime = GetModuleHandleA("d3d9.dll");

	if (runtime == nullptr || GetModuleFileNameA(runtime, path, size) == 0)
		return false;

	return IsUnderSystemDirectory(path);
}

void HoldWrapperUntilInitIfNeeded()
{
	if (g_createDeviceHooked || !g_direct3DCreate9Hook.IsLive())
		return;

	if (DgVoodoo::IsEnabled() && DgVoodoo::IsInstalled())
	{
		LOG("dgVoodoo is on, so CreateDevice is hooked on the game's Direct3D object instead of "
			"a probe");
		return;
	}

	if (Dxvk::IsEnabled() && Dxvk::IsInstalled())
	{
		LOG("DXVK is on, so CreateDevice is hooked on the game's Direct3D object instead of "
			"a probe");
		return;
	}

	char runtime[MAX_PATH] = {};

	if (!RuntimeIsTheSystems(runtime, MAX_PATH))
	{
		InterlockedExchange(&g_holdUntilInit, 1);
		LOG("d3d9.dll is %s, not the system's, so no probe object is made through it. The game's "
			"Direct3DCreate9 waits until the mod has finished installing its hooks, so the wrapper never starts "
			"while the mod is patching code", runtime);
		return;
	}

	// Do not call Direct3DCreate9 from InitThread during startup: loading the GPU driver
	// acquires bcrypt's critical section and then calls LoadLibrary (LdrpLoaderLock), which
	// deadlocks with SteamAPI_Init loading steamclient.dll on the main thread.
	LOG("Direct3DCreate9 hooked; CreateDevice will be hooked when the game creates Direct3D9");
}

bool ProbeAllowed()
{
	char runtime[MAX_PATH] = {};

	if (!RuntimeIsTheSystems(runtime, MAX_PATH))
	{
		BootTrace("d3d9.dll is %s, not the system's, so the mod builds no probe device on it", runtime);
		return false;
	}

	if ((DgVoodoo::IsEnabled() && DgVoodoo::IsInstalled()) || (Dxvk::IsEnabled() && Dxvk::IsInstalled()))
	{
		BootTrace("a translation layer is on, so the mod builds no probe device");
		return false;
	}

	return g_direct3DCreate9Hook.IsLive();
}

void* ProbePresent(IDirect3D9* d3d9, HWND window)
{
	void** const vtable = *reinterpret_cast<void***>(d3d9);
	const CreateDevice_t create = g_createDeviceHook.IsLive() ? g_createDeviceHook.Original()
		: reinterpret_cast<CreateDevice_t>(vtable[kCreateDeviceIndex]);

	D3DPRESENT_PARAMETERS parameters = {};
	parameters.Windowed = TRUE;
	parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
	parameters.BackBufferFormat = D3DFMT_UNKNOWN;
	parameters.hDeviceWindow = window;

	IDirect3DDevice9* device = nullptr;
	const HRESULT made = create(d3d9, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, kProbeBehavior, &parameters,
		&device);

	if (FAILED(made) || device == nullptr)
	{
		BootTrace("the probe device could not be made (0x%08lx)", static_cast<unsigned long>(made));
		return nullptr;
	}

	void* const present = (*reinterpret_cast<void***>(device))[kPresentIndex];
	device->Release();

	return present;
}

IDirect3D9* WINAPI HookedDirect3DCreate9(UINT sdkVersion)
{
	InterlockedExchange(&g_direct3D9Seen, 1);
	ReclaimCrashHandler();
	LOG("Direct3DCreate9 asked for, sdk %u", sdkVersion);

	if (g_holdUntilInit != 0 && g_initFinished != nullptr)
	{
		const DWORD before = GetTickCount();
		const DWORD waited = WaitForSingleObject(g_initFinished, kInitWaitMs);

		LOG("Direct3DCreate9 held %lu ms for the mod's hooks%s", GetTickCount() - before,
			waited == WAIT_OBJECT_0 ? "" : ", gave up waiting");
	}

	IDirect3D9* d3d9 = D3D9On12::Create(sdkVersion);

	if (d3d9 == nullptr)
		d3d9 = Creator()(sdkVersion);

	LOG("Direct3DCreate9 called, sdk %u -> 0x%p", sdkVersion, (void*)d3d9);

	D3D9Wrapper::OnDirect3D9Created(d3d9);
	return d3d9;
}

}

void D3D9Wrapper::OnDirect3D9Created(IDirect3D9* d3d9)
{
	if (d3d9 != nullptr)
	{
		InterlockedExchange(&g_direct3D9Seen, 1);
		g_seenD3D9 = d3d9;
	}

	HookCreateDeviceFrom(d3d9);
}

bool D3D9Wrapper::WasDirect3D9Created()
{
	return InterlockedCompareExchange(&g_direct3D9Seen, 0, 0) != 0;
}

bool D3D9Wrapper::RecoverMissedDevice()
{
	if (D3D9Proxy::IsActive() || DeviceHooks::IsInstalled() || g_createDeviceHooked || !ProbeAllowed())
		return false;

	IDirect3D9* const d3d9 = g_direct3DCreate9Hook.Original()(D3D_SDK_VERSION);

	if (d3d9 == nullptr)
	{
		BootTrace("no probe Direct3D9 object, so the missed device stays missed");
		return false;
	}

	const HWND window = CreateWindowExA(0, kProbeWindowClass, "", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
		GetModuleHandleA(nullptr), nullptr);
	void* const present = window != nullptr ? ProbePresent(d3d9, window) : nullptr;

	d3d9->Release();

	if (window != nullptr)
		DestroyWindow(window);

	if (present == nullptr || !DeviceHooks::WatchPresent(present))
	{
		BootTrace("the game built its Direct3D device before the mod hooked it and the fallback could not "
			"watch Present, so the overlay will not appear this run");
		return false;
	}

	BootTrace("the game built its Direct3D device before the mod hooked it; Present at 0x%p is watched "
		"instead, so the overlay starts on the next frame", present);
	return true;
}

void D3D9Wrapper::MarkInitializationFinished()
{
	if (g_initFinished != nullptr)
		SetEvent(g_initFinished);
}

bool D3D9Wrapper::InstallHooks()
{
	if (D3D9Proxy::IsActive())
	{
		if (D3D9Proxy::RealModule() == nullptr)
		{
			LOG("Loaded as d3d9.dll but the real runtime could not be loaded. The game will "
				"not get a Direct3D device.");
			return false;
		}

		LOG("Loaded as d3d9.dll: the mod is the runtime the game calls, no export hook "
			"needed.");

		if (g_seenD3D9 != nullptr && !g_createDeviceHooked)
			OnDirect3D9Created(g_seenD3D9);

		return true;
	}

	if (!HookManager::WaitForModule("d3d9.dll", 10000))
	{
		LOG("d3d9.dll was not loaded in time");
		return false;
	}

	if (Compat::IsRtssPresent())
		LOG("RTSS is running. Installing behind its hooks rather than over them.");

	if (!g_direct3DCreate9Hook.InstallApi("d3d9.dll", "Direct3DCreate9", &HookedDirect3DCreate9))
		return false;

	if (!HookManager::EnableAllHooks())
		return false;

	HoldWrapperUntilInitIfNeeded();
	return true;
}
