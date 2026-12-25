#include "D3D9/Present12/Presenter.h"

#include "Core/ComRef.h"
#include "Core/logger.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Overlay12/OverlayCompositor.h"
#include "D3D9/Present12/CommandRing.h"
#include "D3D9/Present12/FrameMailbox.h"
#include "D3D9/Present12/PresentRules.h"
#include "D3D9/Present12/PredictionClock.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <d3d12.h>
#include <d3d9on12.h>
#include <dxgi1_5.h>

#include <atomic>
#include <cstdio>
#include <string>

namespace {

constexpr UINT kSwapBuffers = 3;
constexpr UINT kMaxFrameLatency = 1;
constexpr DWORD kLatencyWaitMs = 100;
constexpr DWORD kStopWaitMs = 2000;
constexpr int kStopWaitTries = 5;
constexpr int kRetryIntervalFrames = 30;
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr LONG kReportEvery = 3600;
constexpr int kTickRate = 60;
constexpr int kLeastPredictedRate = 62;
constexpr DWORD kMillisecondsPerSecond = 1000;
constexpr DWORD kLongHideMs = 10000;

using CreateDXGIFactory2_t = HRESULT(WINAPI*)(UINT, REFIID, void**);
using AvSetMmThreadCharacteristicsW_t = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
using AvRevertMmThreadCharacteristics_t = BOOL(WINAPI*)(HANDLE);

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
HWND g_window = nullptr;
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
volatile LONG g_predicted = 0;
volatile LONG g_notPredicted = 0;
uint32_t g_slotSerials[FrameMailbox::kSlots] = {};
uint32_t g_shownSerial = 0;
SRWLOCK g_predictorLock = SRWLOCK_INIT;
std::atomic<IPicturePredictor*> g_predictor{ nullptr };
volatile LONG g_testRate = 0;
volatile LONG g_refreshRate = 0;
bool g_running = false;
bool g_failed = false;
int g_retryCountdown = 0;
bool g_loggedFormat = false;
bool g_tearingSupported = false;
bool g_hasLatencyToken = false;
std::atomic<bool> g_occluded{ false };

enum class Visibility : uint8_t
{
	Shown,
	Minimized,
	Covered
};

Visibility g_visibility = Visibility::Shown;
DWORD g_hiddenAt = 0;
LONG g_hiddenTicks = 0;
bool g_longHideLogged = false;
bool g_waitLogged = false;
SRWLOCK g_statusLock = SRWLOCK_INIT;
char g_status[384] = "Off: the device presents its own frames.";

void SetStatus(const char* text)
{
	AcquireSRWLockExclusive(&g_statusLock);
	strncpy_s(g_status, text, _TRUNCATE);
	ReleaseSRWLockExclusive(&g_statusLock);
	LOG("[Presenter] %s", text);
}

void Fail(const char* what, HRESULT result)
{
	char text[160] = {};
	if (D3D9On12::IsNative())
	{
		// Native mode has no D3D9 fallback presenter; retry after a short backoff instead of locking out permanently.
		sprintf_s(text, "%s (0x%08lx), retrying native presentation", what, static_cast<unsigned long>(result));
		SetStatus(text);
		g_retryCountdown = kRetryIntervalFrames;
		return;
	}

	sprintf_s(text, "%s (0x%08lx), so the device presents its own frames", what, static_cast<unsigned long>(result));
	SetStatus(text);
	g_failed = true;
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

	LOG_DEBUG("[Presenter] %s", Presenter::StatsText().c_str());
}

bool PresentSlot(int slotIndex)
{
	ID3D12GraphicsCommandList* const list = g_renderRing.Begin();

	if (list == nullptr)
		return false;

	const int ringSlot = g_renderRing.CurrentSlot();
	ID3D12Resource* const target = g_swapBuffers[g_swapChain->GetCurrentBackBufferIndex()].Get();
	const D3D12_RESOURCE_BARRIER toCopy = Transition(target, D3D12_RESOURCE_STATE_PRESENT,
		D3D12_RESOURCE_STATE_COPY_DEST);

	list->ResourceBarrier(1, &toCopy);
	list->CopyResource(target, g_slots[slotIndex].resource.Get());

	if (Overlay12::HasContent())
	{
		const D3D12_RESOURCE_BARRIER toRender = Transition(target, D3D12_RESOURCE_STATE_COPY_DEST,
			D3D12_RESOURCE_STATE_RENDER_TARGET);
		const D3D12_RESOURCE_BARRIER toPresent = Transition(target, D3D12_RESOURCE_STATE_RENDER_TARGET,
			D3D12_RESOURCE_STATE_PRESENT);
		list->ResourceBarrier(1, &toRender);
		Overlay12::Composite(list, target, ringSlot);
		list->ResourceBarrier(1, &toPresent);
	}
	else
	{
		const D3D12_RESOURCE_BARRIER toPresent = Transition(target, D3D12_RESOURCE_STATE_COPY_DEST,
			D3D12_RESOURCE_STATE_PRESENT);
		list->ResourceBarrier(1, &toPresent);
	}

	return g_renderRing.Submit(D3D9On12::Queue()) != 0;
}

void CompositeOverlayOnTarget()
{
	if (!Overlay12::HasContent())
		return;

	ID3D12GraphicsCommandList* const list = g_renderRing.Begin();
	if (list == nullptr)
		return;

	const int ringSlot = g_renderRing.CurrentSlot();
	ID3D12Resource* const target = g_swapBuffers[g_swapChain->GetCurrentBackBufferIndex()].Get();
	const D3D12_RESOURCE_BARRIER toRender = Transition(target, D3D12_RESOURCE_STATE_PRESENT,
		D3D12_RESOURCE_STATE_RENDER_TARGET);
	const D3D12_RESOURCE_BARRIER toPresent = Transition(target, D3D12_RESOURCE_STATE_RENDER_TARGET,
		D3D12_RESOURCE_STATE_PRESENT);

	list->ResourceBarrier(1, &toRender);
	Overlay12::Composite(list, target, ringSlot);
	list->ResourceBarrier(1, &toPresent);
	(void)g_renderRing.Submit(D3D9On12::Queue());
}

int64_t Now()
{
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

int64_t Frequency()
{
	LARGE_INTEGER frequency = {};
	QueryPerformanceFrequency(&frequency);
	return frequency.QuadPart;
}

bool Testing()
{
	return InterlockedCompareExchange(&g_testRate, 0, 0) > 0;
}

LONG PredictableRefreshRate()
{
	const LONG refreshRate = InterlockedCompareExchange(&g_refreshRate, 0, 0);
	return refreshRate >= kLeastPredictedRate ? refreshRate : 0;
}

int PredictedRate()
{
	if (g_predictor.load(std::memory_order_acquire) == nullptr)
		return 0;

	const LONG testRate = InterlockedCompareExchange(&g_testRate, 0, 0);
	return testRate > 0 ? testRate : PredictableRefreshRate();
}

DWORD WakeTimeout()
{
	const int rate = PredictedRate();
	if (rate == 0)
		return INFINITE;

	const DWORD period = kMillisecondsPerSecond / static_cast<DWORD>(rate);
	const DWORD timeout = Testing() ? period : period / 2;
	return timeout > 0 ? timeout : 1;
}

bool ArmPredictionTimer(HANDLE timer, int64_t now, int64_t lastPresent, int rate, bool vsyncOn, int64_t frequency)
{
	if (timer == nullptr || rate <= 0 || lastPresent == 0 || frequency <= 0)
		return false;

	const int64_t refreshTicks = frequency / rate;
	const int64_t maxLead = frequency / 500;
	const int64_t lead = vsyncOn ? (refreshTicks / 4 < maxLead ? refreshTicks / 4 : maxLead) : 0;
	const int64_t targetWake = lastPresent + refreshTicks - lead;
	const int64_t minWait = frequency / 2000;
	const int64_t remain = targetWake - now > minWait ? targetWake - now : minWait;

	LARGE_INTEGER due = {};
	due.QuadPart = -(remain * 10000000LL / frequency);
	if (due.QuadPart >= 0)
		due.QuadPart = -1;

	return SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) != FALSE;
}

void AcquireLatencyToken(bool testing)
{
	// DXGI's waitable object is a semaphore of count kMaxFrameLatency; only Present returns a token.
	if (testing || g_hasLatencyToken || g_latencyWaitable == nullptr)
		return;

	if (WaitForSingleObject(g_latencyWaitable, kLatencyWaitMs) == WAIT_OBJECT_0)
		g_hasLatencyToken = true;
}

std::string DescribeWindow(HWND window)
{
	PresentRules::WindowState state = {};

	if (window == nullptr)
		return "no window";

	state.minimized = IsIconic(window) != FALSE;
	state.visible = IsWindowVisible(window) != FALSE;
	state.inFront = GetForegroundWindow() == window;
	GetWindowRect(window, &state.frame);
	GetClientRect(window, &state.client);

	return PresentRules::DescribeWindow(state);
}

const char* HiddenReason(Visibility visibility)
{
	return visibility == Visibility::Minimized ? "the window is minimized" : "DXGI reports the window as covered";
}

void NoteShown()
{
	if (g_visibility == Visibility::Shown)
		return;

	g_visibility = Visibility::Shown;
	LOG("[Presenter] showing frames again after %lu ms, %ld game frame(s) not shown | %s",
		static_cast<unsigned long>(GetTickCount() - g_hiddenAt), g_hiddenTicks, DescribeWindow(g_window).c_str());
}

void NoteStillHidden(HRESULT result)
{
	++g_hiddenTicks;

	if (g_longHideLogged || GetTickCount() - g_hiddenAt < kLongHideMs)
		return;

	g_longHideLogged = true;
	LOG("[Presenter] still not showing after %lu ms, %s (0x%08lx) | %s",
		static_cast<unsigned long>(GetTickCount() - g_hiddenAt), HiddenReason(g_visibility),
		static_cast<unsigned long>(result), DescribeWindow(g_window).c_str());
}

void NoteHidden(Visibility visibility, HRESULT result)
{
	if (visibility == g_visibility)
	{
		NoteStillHidden(result);
		return;
	}

	if (g_visibility == Visibility::Shown)
	{
		g_hiddenAt = GetTickCount();
		g_hiddenTicks = 0;
		g_longHideLogged = false;
	}

	++g_hiddenTicks;
	g_visibility = visibility;
	LOG("[Presenter] frames stopped, %s (0x%08lx) | %s", HiddenReason(visibility),
		static_cast<unsigned long>(result), DescribeWindow(g_window).c_str());
}

void NoteWaitingForWindow(HWND window)
{
	if (g_waitLogged)
		return;

	g_waitLogged = true;
	LOG("[Presenter] not starting while the window is minimized | %s", DescribeWindow(window).c_str());
}

bool ShowTick(PredictionClock& clock, bool testing)
{
	const int slot = g_mailbox.BeginRead();

	if (slot == FrameMailbox::kNone)
		return false;

	if (g_window != nullptr && IsIconic(g_window))
	{
		g_mailbox.EndRead();
		g_occluded.store(true, std::memory_order_release);
		NoteHidden(Visibility::Minimized, S_OK);
		return false;
	}

	if (g_occluded.load(std::memory_order_acquire))
	{
		const HRESULT test = g_swapChain->Present(0, DXGI_PRESENT_TEST);

		if (test == DXGI_STATUS_OCCLUDED)
		{
			g_mailbox.EndRead();
			NoteHidden(Visibility::Covered, test);
			return false;
		}
		g_occluded.store(false, std::memory_order_release);
	}

	AcquireLatencyToken(testing);
	const bool submitted = PresentSlot(slot);
	const uint32_t serial = g_slotSerials[slot];
	g_mailbox.EndRead();

	if (!submitted)
	{
		D3D9On12::CheckDeviceLoss("a frame's commands", E_FAIL);
		return false;
	}

	clock.OnTickShown(Now());
	g_shownSerial = serial;
	return true;
}

bool ShowPrediction(const PredictionClock& clock, bool vsyncOn, int rate, int64_t frequency, bool testing)
{
	if (g_occluded.load(std::memory_order_acquire) && !testing)
		return false;

	if (WaitForSingleObject(g_frameReady, 0) == WAIT_OBJECT_0)
	{
		SetEvent(g_frameReady);
		return false;
	}

	AcquireLatencyToken(testing);

	if (WaitForSingleObject(g_frameReady, 0) == WAIT_OBJECT_0)
	{
		SetEvent(g_frameReady);
		return false;
	}

	const int64_t now = Now();
	const int64_t targetTime = (vsyncOn && rate > 0) ? now + (frequency / rate) / 2 : now;
	const float ahead = clock.Ahead(targetTime);

	if (!clock.Predicts(ahead))
		return false;

	AcquireSRWLockShared(&g_predictorLock);
	IPicturePredictor* const predictor = g_predictor.load(std::memory_order_acquire);
	ID3D12Resource* const target = g_swapBuffers[g_swapChain->GetCurrentBackBufferIndex()].Get();
	const bool drawn = predictor != nullptr && predictor->Predict(g_shownSerial, ahead, target);
	ReleaseSRWLockShared(&g_predictorLock);
	InterlockedIncrement(drawn ? &g_predicted : &g_notPredicted);
	return drawn;
}

void PresentShown()
{
	const UINT interval = Testing() ? 0 : static_cast<UINT>(InterlockedCompareExchange(&g_syncInterval, 0, 0));
	const UINT flags = (interval == 0 && g_tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0;
	const HRESULT result = g_swapChain->Present(interval, flags);

	// DXGI only releases a frame-latency semaphore token on a non-occluded successful Present.
	if (result == S_OK)
	{
		g_hasLatencyToken = false;
		g_occluded.store(false, std::memory_order_release);
		NoteShown();
	}
	else if (result == DXGI_STATUS_OCCLUDED)
	{
		g_occluded.store(true, std::memory_order_release);
		NoteHidden(Visibility::Covered, result);
	}

	if (FAILED(result))
	{
		if (InterlockedIncrement(&g_presentFailures) == 1)
			LOG("[Presenter] the swap chain refused a frame (0x%08lx)", static_cast<unsigned long>(result));

		D3D9On12::CheckDeviceLoss("Present", result);
	}

	ReportPresent();
	D3D9On12::LogDebugMessages();
}

int ReadRefreshRate(HWND window);

DWORD WINAPI RenderThread(void*)
{
	HANDLE mmcssTask = nullptr;
	AvRevertMmThreadCharacteristics_t revertMmcss = nullptr;
	if (const HMODULE avrt = D3D9On12::LoadSystemModule("avrt.dll"))
	{
		const auto setMmcss = reinterpret_cast<AvSetMmThreadCharacteristicsW_t>(
			GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW"));
		revertMmcss = reinterpret_cast<AvRevertMmThreadCharacteristics_t>(
			GetProcAddress(avrt, "AvRevertMmThreadCharacteristics"));
		DWORD taskIndex = 0;
		if (setMmcss != nullptr)
			mmcssTask = setMmcss(L"Games", &taskIndex);
	}

	const int64_t frequency = Frequency();
	PredictionClock clock(frequency);
	HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (timer == nullptr)
		timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);

	int64_t lastPresentTime = 0;
	HMONITOR lastMonitor = g_window != nullptr ? MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST) : nullptr;
	int monitorCheck = 0;

	for (;;)
	{
		const bool testing = Testing();
		const int rate = g_occluded.load(std::memory_order_acquire) && !testing ? 0 : PredictedRate();
		const bool vsyncOn = !testing && InterlockedCompareExchange(&g_syncInterval, 0, 0) > 0;
		const bool armed = ArmPredictionTimer(timer, Now(), lastPresentTime, rate, vsyncOn, frequency);
		const HANDLE wakers[3] = { g_stop, g_frameReady, timer };
		const DWORD count = armed ? 3u : 2u;
		const DWORD timeout = armed ? INFINITE : WakeTimeout();
		const DWORD woke = WaitForMultipleObjects(count, wakers, FALSE, timeout);

		if (woke == WAIT_OBJECT_0)
			break;

		if (ShowTick(clock, testing))
		{
			PresentShown();
			lastPresentTime = Now();
			if (++monitorCheck >= 60 && g_window != nullptr)
			{
				monitorCheck = 0;
				const HMONITOR current = MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST);
				if (current != lastMonitor)
				{
					lastMonitor = current;
					InterlockedExchange(&g_refreshRate, ReadRefreshRate(g_window));
				}
			}
			continue;
		}

		const bool predictionDue = woke == WAIT_TIMEOUT || (armed && woke == WAIT_OBJECT_0 + 2);
		if (!predictionDue)
			continue;

		// Presenting a 120 Hz test rate on a 60 Hz monitor made the GPU wait for DWM to free a buffer, on the queue the game shares,
		// and the game fell to 30 fps; the test pictures are drawn and counted, not shown.
		if (ShowPrediction(clock, vsyncOn, rate, frequency, testing) && !testing)
		{
			if (WaitForSingleObject(g_frameReady, 0) == WAIT_OBJECT_0)
				SetEvent(g_frameReady);
			else
			{
				CompositeOverlayOnTarget();
				PresentShown();
				lastPresentTime = Now();
			}
		}
	}

	if (timer != nullptr)
		CloseHandle(timer);

	if (mmcssTask != nullptr && revertMmcss != nullptr)
		revertMmcss(mmcssTask);

	return 0;
}

int ReadRefreshRate(HWND window)
{
	MONITORINFOEXA monitor = {};
	monitor.cbSize = sizeof(monitor);
	DEVMODEA mode = {};
	mode.dmSize = sizeof(mode);

	if (!GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
		!EnumDisplaySettingsA(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode) || mode.dmDisplayFrequency <= 1)
	{
		return kTickRate;
	}

	return static_cast<int>(mode.dmDisplayFrequency);
}

UINT SwapChainFlags()
{
	return DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT |
		(g_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u);
}

void DrainQueue()
{
	ID3D12Device* const device = D3D9On12::Device();
	ID3D12CommandQueue* const queue = D3D9On12::Queue();
	if (device == nullptr || queue == nullptr)
		return;

	ComRef<ID3D12Fence> fence;
	if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), fence.OutVoid())))
		return;

	HANDLE event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	if (event == nullptr)
		return;

	if (SUCCEEDED(queue->Signal(fence.Get(), 1)) && fence->GetCompletedValue() < 1)
	{
		if (SUCCEEDED(fence->SetEventOnCompletion(1, event)))
		{
			for (int attempt = 0; attempt < kStopWaitTries; ++attempt)
			{
				if (WaitForSingleObject(event, kStopWaitMs) == WAIT_OBJECT_0)
					break;
				if (device->GetDeviceRemovedReason() != S_OK)
					break;
			}
		}
	}

	CloseHandle(event);
}

bool AcquireSwapBuffers()
{
	for (UINT index = 0; index < kSwapBuffers; ++index)
	{
		const HRESULT result = D3D9On12::SwapBuffer(g_swapChain.Get(), index, g_swapBuffers[index].Out());

		if (FAILED(result))
		{
			Fail("a swap chain buffer could not be read", result);
			return false;
		}
	}

	return true;
}

bool CreateSwapChain(HWND window)
{
	const HMODULE dxgi = D3D9On12::DxgiModule();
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

	g_tearingSupported = false;
	ComRef<IDXGIFactory5> factory5;
	if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory5), factory5.OutVoid())))
	{
		BOOL tearing = FALSE;
		if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))) &&
			tearing)
		{
			g_tearingSupported = true;
		}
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
	desc.Flags = SwapChainFlags();

	ComRef<IDXGISwapChain1> swapChain;
	result = factory->CreateSwapChainForHwnd(D3D9On12::SwapChainOwner(), window, &desc, nullptr, nullptr, swapChain.Out());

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
	g_window = window;
	g_hasLatencyToken = false;
	g_occluded.store(false, std::memory_order_release);

	return AcquireSwapBuffers();
}

bool ResizeSwapChain()
{
	const HRESULT result = g_swapChain->ResizeBuffers(kSwapBuffers, static_cast<UINT>(g_width), g_height,
		kFormat, SwapChainFlags());
	if (FAILED(result))
	{
		LOG("[Presenter] ResizeBuffers(%llux%u) failed (0x%08lx), recreating swap chain",
			static_cast<unsigned long long>(g_width), g_height, static_cast<unsigned long>(result));
		return false;
	}

	g_occluded.store(false, std::memory_order_release);
	return AcquireSwapBuffers();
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

void ReleaseFrameResources()
{
	g_gameRing.Release();
	g_renderRing.Release();
	DrainQueue();

	for (Slot& slot : g_slots)
		slot.resource.Reset();

	for (ComRef<ID3D12Resource>& buffer : g_swapBuffers)
		buffer.Reset();

	D3D9On12::ReleaseSwapBuffers();
	g_mailbox.Reset();
	g_width = 0;
	g_height = 0;
}

void ReleaseSwapChain()
{
	ReleaseFrameResources();

	if (g_latencyWaitable != nullptr)
		CloseHandle(g_latencyWaitable);

	g_latencyWaitable = nullptr;
	g_swapChain.Reset();
	g_window = nullptr;
	g_hasLatencyToken = false;
	g_occluded.store(false, std::memory_order_release);
	DrainQueue();
}

bool StopThread()
{
	if (g_thread == nullptr)
		return true;

	SetEvent(g_stop);
	bool stopped = false;
	for (int attempt = 0; attempt < kStopWaitTries; ++attempt)
	{
		if (WaitForSingleObject(g_thread, kStopWaitMs) == WAIT_OBJECT_0)
		{
			stopped = true;
			break;
		}
	}
	if (!stopped)
		return false;

	CloseHandle(g_thread);
	g_thread = nullptr;
	ResetEvent(g_stop);
	return true;
}

void Stop(const char* why, bool keepSwapChain = false)
{
	if (!g_running)
	{
		if (!keepSwapChain && g_swapChain)
			ReleaseSwapChain();
		return;
	}

	g_running = false;

	if (!StopThread())
	{
		Fail("the render thread did not stop", E_ABORT);
		return;
	}

	if (keepSwapChain)
		ReleaseFrameResources();
	else
		ReleaseSwapChain();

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
		ReleaseSwapChain();
		return false;
	}

	if (!CreateSlots())
	{
		ReleaseSwapChain();
		return false;
	}

	bool swapReady = false;
	if (g_swapChain && g_window == window)
		swapReady = ResizeSwapChain();

	if (!swapReady)
	{
		if (g_swapChain)
		{
			ReleaseSwapChain();
			g_width = source.Width;
			g_height = source.Height;
			if (!g_gameRing.Create(D3D9On12::Device()) || !g_renderRing.Create(D3D9On12::Device()) || !CreateSlots())
			{
				ReleaseSwapChain();
				return false;
			}
		}

		if (!CreateSwapChain(window))
		{
			ReleaseSwapChain();
			return false;
		}
	}

	InterlockedExchange(&g_refreshRate, ReadRefreshRate(window));
	g_shownSerial = 0;
	g_thread = CreateThread(nullptr, 0, &RenderThread, nullptr, 0, nullptr);

	if (g_thread == nullptr)
	{
		Fail("the render thread could not be started", HRESULT_FROM_WIN32(GetLastError()));
		ReleaseSwapChain();
		return false;
	}

	SetThreadPriority(g_thread, THREAD_PRIORITY_ABOVE_NORMAL);
	g_running = true;

	char text[320] = {};
	sprintf_s(text, "Running: the mod presents %llux%u frames from its render thread on window 0x%p at %ld Hz | %s",
		static_cast<unsigned long long>(g_width), g_height, static_cast<void*>(window), g_refreshRate,
		DescribeWindow(window).c_str());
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
			LOG("[Presenter] the back buffer is DXGI format %d, not B8G8R8A8, so the device presents its own "
				"frames", static_cast<int>(source.Format));
			g_loggedFormat = true;
		}

		Stop("Off: the back buffer's format does not fit a flip swap chain.");
		return false;
	}

	if (g_running && source.Width == g_width && source.Height == g_height && window == g_window)
		return true;

	Stop("Restarting for a new back buffer size.", D3D9On12::IsNative() && window == g_window);
	return !g_failed && Start(window, source);
}

uint32_t PictureSerial()
{
	AcquireSRWLockShared(&g_predictorLock);
	IPicturePredictor* const predictor = g_predictor.load(std::memory_order_acquire);
	const uint32_t serial = predictor != nullptr ? predictor->PictureSerial() : 0;
	ReleaseSRWLockShared(&g_predictorLock);
	return serial;
}

UINT64 CopyResourceToSlot(ID3D12Resource* source, const D3D12_RESOURCE_DESC& desc, uint32_t serial)
{
	const int slotIndex = g_mailbox.BeginWrite();
	ID3D12GraphicsCommandList* const list = slotIndex == FrameMailbox::kNone ? nullptr : g_gameRing.Begin();

	if (list == nullptr)
		return 0;

	Slot& slot = g_slots[slotIndex];
	const bool multisampled = desc.SampleDesc.Count > 1;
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
	g_slotSerials[slotIndex] = serial;

	if (copied != 0)
		g_mailbox.EndWrite();

	return copied;
}

UINT64 CopyToSlot(const Handoff& handoff)
{
	return CopyResourceToSlot(handoff.resource.Get(), handoff.desc, PictureSerial());
}

}

void Presenter::PrepareParameters(D3DPRESENT_PARAMETERS& parameters)
{
	if (!D3D9On12::PresentsItself())
		return;

	const D3DFORMAT format = PresentRules::BackBufferFormat(parameters.BackBufferFormat, parameters.Windowed);

	if (format == parameters.BackBufferFormat)
		return;

	LOG("[Presenter] back buffer format %d -> %d, so the mod's flip swap chain can take it as is",
		static_cast<int>(parameters.BackBufferFormat), static_cast<int>(format));
	parameters.BackBufferFormat = format;
}

void Presenter::ShowGameItsFormat(D3DPRESENT_PARAMETERS& parameters, D3DFORMAT asked)
{
	if (!D3D9On12::PresentsItself())
		return;

	parameters.BackBufferFormat = PresentRules::FormatShownToGame(asked, parameters.BackBufferFormat);
}

bool Presenter::Present(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& parameters, HWND window)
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

	InterlockedExchange(&g_syncInterval, static_cast<LONG>(PresentRules::SyncInterval(parameters.PresentationInterval)));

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

bool Presenter::PresentNative(ID3D12Resource* picture, uint32_t serial, const D3DPRESENT_PARAMETERS& parameters,
	HWND window)
{
	if (!D3D9On12::IsNative() || g_failed || picture == nullptr || window == nullptr)
		return false;

	if (g_retryCountdown > 0)
	{
		--g_retryCountdown;
		return false;
	}

	if (!g_running && IsIconic(window))
	{
		NoteWaitingForWindow(window);
		return false;
	}

	g_waitLogged = false;

	const D3D12_RESOURCE_DESC desc = picture->GetDesc();
	if (!Ready(window, desc))
		return false;

	InterlockedExchange(&g_syncInterval, static_cast<LONG>(PresentRules::SyncInterval(parameters.PresentationInterval)));

	const UINT64 copied = CopyResourceToSlot(picture, desc, serial);
	if (copied == 0)
	{
		GiveUp("the native frame could not be copied for the render thread");
		return false;
	}

	InterlockedIncrement(&g_handed);
	SetEvent(g_frameReady);
	return true;
}

void Presenter::OnDeviceLost()
{
	g_failed = false;
	g_retryCountdown = 0;
	Stop("Stopped for a device reset; it restarts on the next frame.", D3D9On12::IsNative());
}

void Presenter::SetPredictor(IPicturePredictor* predictor, int testRate)
{
	AcquireSRWLockExclusive(&g_predictorLock);
	g_predictor.store(predictor, std::memory_order_release);
	InterlockedExchange(&g_testRate, predictor != nullptr ? testRate : 0);
	ReleaseSRWLockExclusive(&g_predictorLock);
}

int Presenter::RefreshRate()
{
	return static_cast<int>(InterlockedCompareExchange(&g_refreshRate, 0, 0));
}

bool Presenter::IsRunning()
{
	return g_running;
}

bool Presenter::WillPresent()
{
	if (!D3D9On12::PresentsItself() || g_failed)
		return false;

	return D3D9On12::IsNative() || DeviceHooks::GetPresentParameters().Windowed != FALSE;
}

bool Presenter::ScreenOutrunsTicks()
{
	return PredictableRefreshRate() != 0;
}

Presenter::Counts Presenter::PictureCounts()
{
	return { InterlockedCompareExchange(&g_presented, 0, 0), InterlockedCompareExchange(&g_predicted, 0, 0),
		InterlockedCompareExchange(&g_notPredicted, 0, 0) };
}

const char* Presenter::StatusText()
{
	return g_status;
}

std::string Presenter::StatsText()
{
	char text[300] = {};
	sprintf_s(text, "%ld frames handed over, %ld presented, %ld replaced before being shown, %ld present failures, "
		"%ld predicted pictures, %ld not predicted, %ld Hz",
		InterlockedCompareExchange(&g_handed, 0, 0), InterlockedCompareExchange(&g_presented, 0, 0),
		g_mailbox.Dropped(), InterlockedCompareExchange(&g_presentFailures, 0, 0),
		InterlockedCompareExchange(&g_predicted, 0, 0), InterlockedCompareExchange(&g_notPredicted, 0, 0),
		InterlockedCompareExchange(&g_refreshRate, 0, 0));
	return text;
}
