#include "D3D9/Present12/OwnPresenter.h"

#include "Core/ComRef.h"
#include "Core/logger.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Present12/CommandRing.h"
#include "D3D9/Present12/FrameMailbox.h"
#include "D3D9/Present12/OwnPresentRules.h"

#include <d3d12.h>
#include <d3d9on12.h>
#include <dxgi1_4.h>

#include <cstdio>

namespace {

constexpr UINT kSwapBuffers = 3;
constexpr UINT kMaxFrameLatency = 1;
constexpr DWORD kLatencyWaitMs = 100;
constexpr DWORD kStopWaitMs = 2000;
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr LONG kReportEvery = 3600;

using CreateDXGIFactory2_t = HRESULT(WINAPI*)(UINT, REFIID, void**);

struct Slot
{
	ComRef<ID3D12Resource> resource;
	D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
};

struct Handoff
{
	ComRef<IDirect3DDevice9On12> on12;
	ComRef<IDirect3DSurface9> backBuffer;
	ComRef<ID3D12Resource> resource;
	D3D12_RESOURCE_DESC desc = {};
};

ComRef<IDXGISwapChain3> g_swapChain;
ComRef<ID3D12Resource> g_swapBuffers[kSwapBuffers];
HANDLE g_latencyWaitable = nullptr;
Slot g_slots[FrameMailbox::kSlots];
UINT64 g_width = 0;
UINT g_height = 0;
FrameMailbox g_mailbox;
CommandRing g_gameRing;
CommandRing g_renderRing;
HANDLE g_thread = nullptr;
HANDLE g_frameReady = nullptr;
HANDLE g_stop = nullptr;
volatile LONG g_syncInterval = 0;
volatile LONG g_handed = 0;
volatile LONG g_presented = 0;
volatile LONG g_presentFailures = 0;
bool g_running = false;
bool g_failed = false;
bool g_loggedFormat = false;
char g_status[200] = "Off: the device presents its own frames.";

void SetStatus(const char* text)
{
	sprintf_s(g_status, "%s", text);
	LOG("[OwnPresenter] %s", g_status);
}

void Fail(const char* what, HRESULT result)
{
	char text[160] = {};
	sprintf_s(text, "%s (0x%08lx), so the device presents its own frames", what, static_cast<unsigned long>(result));
	SetStatus(text);
	g_failed = true;
}

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
	D3D12_RESOURCE_STATES after)
{
	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = before;
	barrier.Transition.StateAfter = after;
	return barrier;
}

void MoveSlot(ID3D12GraphicsCommandList* list, Slot& slot, D3D12_RESOURCE_STATES after)
{
	if (slot.state == after)
		return;

	const D3D12_RESOURCE_BARRIER barrier = Transition(slot.resource.Get(), slot.state, after);
	list->ResourceBarrier(1, &barrier);
	slot.state = after;
}

void ReportPresent()
{
	const LONG presented = InterlockedIncrement(&g_presented);

	if (presented % kReportEvery != 0)
		return;

	LOG("[OwnPresenter] %s", OwnPresenter::StatsText().c_str());
}

bool PresentSlot(int slotIndex)
{
	ID3D12GraphicsCommandList* const list = g_renderRing.Begin();

	if (list == nullptr)
		return false;

	ID3D12Resource* const target = g_swapBuffers[g_swapChain->GetCurrentBackBufferIndex()].Get();
	const D3D12_RESOURCE_BARRIER toCopy = Transition(target, D3D12_RESOURCE_STATE_PRESENT,
		D3D12_RESOURCE_STATE_COPY_DEST);
	const D3D12_RESOURCE_BARRIER toPresent = Transition(target, D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_PRESENT);

	list->ResourceBarrier(1, &toCopy);
	list->CopyResource(target, g_slots[slotIndex].resource.Get());
	list->ResourceBarrier(1, &toPresent);

	return g_renderRing.Submit(D3D9On12::Queue()) != 0;
}

DWORD WINAPI RenderThread(void*)
{
	const HANDLE wakers[] = { g_stop, g_frameReady };

	while (WaitForMultipleObjects(2, wakers, FALSE, INFINITE) != WAIT_OBJECT_0)
	{
		WaitForSingleObject(g_latencyWaitable, kLatencyWaitMs);

		const int slot = g_mailbox.BeginRead();

		if (slot == FrameMailbox::kNone)
			continue;

		const bool submitted = PresentSlot(slot);
		g_mailbox.EndRead();

		if (!submitted)
			continue;

		const HRESULT result = g_swapChain->Present(static_cast<UINT>(InterlockedCompareExchange(&g_syncInterval, 0, 0)),
			0);

		if (FAILED(result) && InterlockedIncrement(&g_presentFailures) == 1)
			LOG("[OwnPresenter] the swap chain refused a frame (0x%08lx)", static_cast<unsigned long>(result));

		ReportPresent();
		D3D9On12::LogDebugMessages();
	}

	return 0;
}

bool CreateSwapChain(HWND window)
{
	const HMODULE dxgi = D3D9On12::LoadSystemModule("dxgi.dll");
	const auto createFactory = dxgi == nullptr ? nullptr
		: reinterpret_cast<CreateDXGIFactory2_t>(GetProcAddress(dxgi, "CreateDXGIFactory2"));

	ComRef<IDXGIFactory2> factory;
	HRESULT result = createFactory == nullptr ? E_NOINTERFACE
		: createFactory(0, __uuidof(IDXGIFactory2), factory.OutVoid());

	if (FAILED(result))
	{
		Fail("no DXGI factory", result);
		return false;
	}

	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = static_cast<UINT>(g_width);
	desc.Height = g_height;
	desc.Format = kFormat;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = kSwapBuffers;
	desc.Scaling = DXGI_SCALING_STRETCH;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

	ComRef<IDXGISwapChain1> swapChain;
	result = factory->CreateSwapChainForHwnd(D3D9On12::Queue(), window, &desc, nullptr, nullptr, swapChain.Out());

	if (FAILED(result))
	{
		Fail("the game's window refused a flip swap chain", result);
		return false;
	}

	factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
	swapChain->QueryInterface(__uuidof(IDXGISwapChain3), g_swapChain.OutVoid());

	if (!g_swapChain)
	{
		Fail("the swap chain has no IDXGISwapChain3", E_NOINTERFACE);
		return false;
	}

	g_swapChain->SetMaximumFrameLatency(kMaxFrameLatency);
	g_latencyWaitable = g_swapChain->GetFrameLatencyWaitableObject();

	for (UINT index = 0; index < kSwapBuffers; ++index)
	{
		result = g_swapChain->GetBuffer(index, __uuidof(ID3D12Resource), g_swapBuffers[index].OutVoid());

		if (FAILED(result))
		{
			Fail("a swap chain buffer could not be read", result);
			return false;
		}
	}

	return true;
}

bool CreateSlots()
{
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = g_width;
	desc.Height = g_height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = kFormat;
	desc.SampleDesc.Count = 1;

	for (Slot& slot : g_slots)
	{
		slot.state = D3D12_RESOURCE_STATE_COPY_DEST;
		const HRESULT result = D3D9On12::Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
			slot.state, nullptr, __uuidof(ID3D12Resource), slot.resource.OutVoid());

		if (FAILED(result))
		{
			Fail("a frame slot could not be created", result);
			return false;
		}
	}

	return true;
}

void ReleaseAll()
{
	g_gameRing.Release();
	g_renderRing.Release();

	for (Slot& slot : g_slots)
		slot.resource.Reset();

	for (ComRef<ID3D12Resource>& buffer : g_swapBuffers)
		buffer.Reset();

	if (g_latencyWaitable != nullptr)
		CloseHandle(g_latencyWaitable);

	g_latencyWaitable = nullptr;
	g_swapChain.Reset();
	g_mailbox.Reset();
	g_width = 0;
	g_height = 0;
}

bool StopThread()
{
	if (g_thread == nullptr)
		return true;

	SetEvent(g_stop);
	const bool stopped = WaitForSingleObject(g_thread, kStopWaitMs) == WAIT_OBJECT_0;
	CloseHandle(g_thread);
	g_thread = nullptr;
	ResetEvent(g_stop);
	return stopped;
}

void Stop(const char* why)
{
	if (!g_running)
		return;

	g_running = false;

	if (!StopThread())
	{
		Fail("the render thread did not stop", E_ABORT);
		return;
	}

	ReleaseAll();
	SetStatus(why);
}

void GiveUp(const char* what)
{
	Stop("Stopping.");
	Fail(what, E_FAIL);
}

bool Start(HWND window, const D3D12_RESOURCE_DESC& source)
{
	g_width = source.Width;
	g_height = source.Height;

	if (g_frameReady == nullptr)
		g_frameReady = CreateEventA(nullptr, FALSE, FALSE, nullptr);

	if (g_stop == nullptr)
		g_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);

	if (g_frameReady == nullptr || g_stop == nullptr)
	{
		Fail("the render thread's events could not be created", HRESULT_FROM_WIN32(GetLastError()));
		return false;
	}

	if (!g_gameRing.Create(D3D9On12::Device()) || !g_renderRing.Create(D3D9On12::Device()))
	{
		Fail("the command lists could not be created", E_OUTOFMEMORY);
		ReleaseAll();
		return false;
	}

	if (!CreateSlots() || !CreateSwapChain(window))
	{
		ReleaseAll();
		return false;
	}

	g_thread = CreateThread(nullptr, 0, &RenderThread, nullptr, 0, nullptr);

	if (g_thread == nullptr)
	{
		Fail("the render thread could not be started", HRESULT_FROM_WIN32(GetLastError()));
		ReleaseAll();
		return false;
	}

	g_running = true;

	char text[160] = {};
	sprintf_s(text, "Running: the mod presents %llux%u frames from its render thread on window 0x%p",
		static_cast<unsigned long long>(g_width), g_height, static_cast<void*>(window));
	SetStatus(text);
	return true;
}

bool Unwrap(IDirect3DDevice9* device, Handoff& handoff)
{
	if (FAILED(device->QueryInterface(__uuidof(IDirect3DDevice9On12), handoff.on12.OutVoid())) ||
		FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, handoff.backBuffer.Out())) ||
		FAILED(handoff.on12->UnwrapUnderlyingResource(handoff.backBuffer.Get(), D3D9On12::Queue(),
			__uuidof(ID3D12Resource), handoff.resource.OutVoid())))
	{
		return false;
	}

	handoff.desc = handoff.resource->GetDesc();
	return true;
}

void GiveBack(Handoff& handoff, UINT64 copied)
{
	ID3D12Fence* fence = g_gameRing.Fence();
	UINT64 value = copied;
	const UINT syncs = copied != 0 && fence != nullptr ? 1 : 0;

	handoff.resource.Reset();
	handoff.on12->ReturnUnderlyingResource(handoff.backBuffer.Get(), syncs, &value, &fence);
}

bool Ready(HWND window, const D3D12_RESOURCE_DESC& source)
{
	if (source.Format != kFormat)
	{
		if (!g_loggedFormat)
		{
			LOG("[OwnPresenter] the back buffer is DXGI format %d, not B8G8R8A8, so the device presents its own "
				"frames", static_cast<int>(source.Format));
			g_loggedFormat = true;
		}

		Stop("Off: the back buffer's format does not fit a flip swap chain.");
		return false;
	}

	if (g_running && source.Width == g_width && source.Height == g_height)
		return true;

	Stop("Restarting for a new back buffer size.");
	return !g_failed && Start(window, source);
}

UINT64 CopyToSlot(const Handoff& handoff)
{
	const int slotIndex = g_mailbox.BeginWrite();
	ID3D12GraphicsCommandList* const list = slotIndex == FrameMailbox::kNone ? nullptr : g_gameRing.Begin();

	if (list == nullptr)
		return 0;

	Slot& slot = g_slots[slotIndex];
	ID3D12Resource* const source = handoff.resource.Get();
	const bool multisampled = handoff.desc.SampleDesc.Count > 1;
	const D3D12_RESOURCE_STATES read = multisampled ? D3D12_RESOURCE_STATE_RESOLVE_SOURCE
		: D3D12_RESOURCE_STATE_COPY_SOURCE;

	const D3D12_RESOURCE_BARRIER toRead = Transition(source, D3D12_RESOURCE_STATE_COMMON, read);
	list->ResourceBarrier(1, &toRead);

	if (multisampled)
	{
		MoveSlot(list, slot, D3D12_RESOURCE_STATE_RESOLVE_DEST);
		list->ResolveSubresource(slot.resource.Get(), 0, source, 0, kFormat);
	}
	else
	{
		MoveSlot(list, slot, D3D12_RESOURCE_STATE_COPY_DEST);
		list->CopyResource(slot.resource.Get(), source);
	}

	const D3D12_RESOURCE_BARRIER toCommon = Transition(source, read, D3D12_RESOURCE_STATE_COMMON);
	list->ResourceBarrier(1, &toCommon);
	MoveSlot(list, slot, D3D12_RESOURCE_STATE_COPY_SOURCE);

	const UINT64 copied = g_gameRing.Submit(D3D9On12::Queue());

	if (copied != 0)
		g_mailbox.EndWrite();

	return copied;
}

}

void OwnPresenter::PrepareParameters(D3DPRESENT_PARAMETERS& parameters)
{
	if (!D3D9On12::PresentsItself())
		return;

	const D3DFORMAT format = OwnPresentRules::BackBufferFormat(parameters.BackBufferFormat, parameters.Windowed);

	if (format == parameters.BackBufferFormat)
		return;

	LOG("[OwnPresenter] back buffer format %d -> %d, so the mod's flip swap chain can take it as is",
		static_cast<int>(parameters.BackBufferFormat), static_cast<int>(format));
	parameters.BackBufferFormat = format;
}

bool OwnPresenter::Present(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& parameters, HWND window)
{
	if (!D3D9On12::PresentsItself() || g_failed || device == nullptr || window == nullptr)
		return false;

	if (!parameters.Windowed)
	{
		Stop("Off while the game is in exclusive fullscreen: the device presents its own frames.");
		return false;
	}

	Handoff handoff;

	if (!Unwrap(device, handoff))
	{
		GiveUp("the back buffer could not be unwrapped");
		return false;
	}

	if (!Ready(window, handoff.desc))
	{
		GiveBack(handoff, 0);
		return false;
	}

	InterlockedExchange(&g_syncInterval, static_cast<LONG>(OwnPresentRules::SyncInterval(parameters.PresentationInterval)));

	const UINT64 copied = CopyToSlot(handoff);
	GiveBack(handoff, copied);

	if (copied == 0)
	{
		GiveUp("the frame could not be copied for the render thread");
		return false;
	}

	InterlockedIncrement(&g_handed);
	SetEvent(g_frameReady);
	return true;
}

void OwnPresenter::OnDeviceLost()
{
	Stop("Stopped for a device reset; it restarts on the next frame.");
}

const char* OwnPresenter::StatusText()
{
	return g_status;
}

std::string OwnPresenter::StatsText()
{
	char text[200] = {};
	sprintf_s(text, "%ld frames handed over, %ld presented, %ld replaced before being shown, %ld present failures",
		g_handed, g_presented, g_mailbox.Dropped(), g_presentFailures);
	return text;
}
