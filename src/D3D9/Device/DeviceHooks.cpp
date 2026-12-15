#include "D3D9/Device/DeviceHooks.h"
#include "Addons/AddonManager.h"
#include "Core/ThreadRole.h"
#include "Core/Boot/Modules.h"

#include "Core/Profiler.h"
#include "Core/SpikeWatch.h"
#include "Core/Boot/crashdump.h"
#include "Core/Config/interfaces.h"
#include "Core/Harness/CleanFrame.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Core/Boot/Standby.h"
#include "Game/Display/CharaSmoothing.h"
#include "Core/Config/Features.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/ExclusiveSupersample.h"
#include "Web/UpdateInstall.h"
#include "D3D9/Device/ResetClock.h"
#include "D3D9/Device/GraphicsWrapper.h"
#include "Game/Engine/GameOffsets.h"
#include "D3D9/Device/GameCaller.h"
#include "D3D9/Device/PresentTuning.h"
#include "D3D9/Device/PretransformedDraws.h"
#include "D3D9/Device/RenderTargetPool.h"
#include "D3D9/Device/ScaledDeviceState.h"
#include "D3D9/Device/ScaledTargets.h"
#include "D3D9/Device/StageDetail.h"
#include "D3D9/Device/TextureLocks.h"
#include "D3D9/Batch2D/BatchReplay.h"
#include "D3D9/Stage3D/StageProbe.h"
#include "D3D9/Stage3D/StageReplay.h"
#include "D3D9/FrameReplay/FrameReplay.h"
#include "D3D9/Post/SceneUpscale.h"
#include "D3D9/Draw/DrawTrace.h"
#include "D3D9/Draw/TargetDump.h"
#include "D3D9/Post/PostChain.h"
#include "D3D9/Overlay12/OverlayCompositor.h"
#include "D3D9/Present12/Presenter.h"
#include "Core/Boot/BackgroundPriority.h"
#include "Game/Display/DisplaySync.h"
#include "Network/SpectatorCatchUp.h"
#include "Game/Engine/GameState.h"
#include "Game/Stages/BgGrade.h"
#include "Game/Stages/BgClear.h"
#include "Game/Stages/BgVertexProbe.h"
#include "Game/Stages/StageCapture.h"
#include "Network/NetLink.h"
#include "Hooks/GameHook.h"
#include "Training/StageColor.h"
#include "D3D9/Draw/FrozenFrame.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "Palette/PaletteDrawProbe.h"
#include "Palette/PaletteTexture.h"
#include "Screens/ScreenDirector.h"
#include "Overlay/Framework/WindowManager.h"
#include "Training/FrameStepper.h"

#include <MinHook.h>
#include <cstring>

namespace {

constexpr int kResetIndex = 16;
constexpr int kPresentIndex = 17;
constexpr unsigned kSceneWidth = 1280;
constexpr unsigned kSceneHeight = 720;

constexpr int kClearIndex = 43;
constexpr int kSetTextureIndex = 65;
constexpr int kDrawPrimitiveIndex = 81;
constexpr int kDrawIndexedPrimitiveIndex = 82;
constexpr int kDrawPrimitiveUPIndex = 83;
constexpr int kDrawIndexedPrimitiveUPIndex = 84;

using Reset_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using SetTexture_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
using Clear_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD,
	D3DCOLOR, float, DWORD);
using DrawPrimitive_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
using DrawIndexedPrimitive_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE,
	INT, UINT, UINT, UINT, UINT);
using DrawPrimitiveUP_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT,
	const void*, UINT);
using DrawIndexedPrimitiveUP_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE,
	UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);

GameHook<Reset_t> g_resetHook("IDirect3DDevice9::Reset");
GameHook<Present_t> g_presentHook("IDirect3DDevice9::Present");
GameHook<SetTexture_t> g_setTextureHook("IDirect3DDevice9::SetTexture");
GameHook<Clear_t> g_clearHook("IDirect3DDevice9::Clear");
GameHook<DrawPrimitive_t> g_drawPrimitiveHook("IDirect3DDevice9::DrawPrimitive");
GameHook<DrawIndexedPrimitive_t> g_drawIndexedPrimitiveHook("IDirect3DDevice9::DrawIndexedPrimitive");
GameHook<DrawPrimitiveUP_t> g_drawPrimitiveUPHook("IDirect3DDevice9::DrawPrimitiveUP");
GameHook<DrawIndexedPrimitiveUP_t> g_drawIndexedPrimitiveUPHook("IDirect3DDevice9::DrawIndexedPrimitiveUP");

volatile LONG g_presentCount = 0;
volatile LONG g_deviceLost = 0;
volatile LONG g_resetGeneration = 0;

IDirect3DDevice9* g_device = nullptr;
D3DPRESENT_PARAMETERS g_presentParameters = {};
bool g_installed = false;
volatile LONG g_watching = 0;
bool g_setTextureActive = true;
bool g_drawsActive = true;
bool g_clearActive = true;
bool g_copiesActive = false;
bool g_inModRender = false;

void SyncDrawHooks();

struct ModRenderGuard
{
	bool prev;
	ModRenderGuard() : prev(g_inModRender) { g_inModRender = true; }
	~ModRenderGuard() { g_inModRender = prev; }
};

const char* HeldDefaultResources()
{
	static char text[160];

	const int palettes = PaletteTexture::HeldVolatileCount();
	const int pooled = RenderTargetPool::HeldCount();

	snprintf(text, sizeof(text), "%s%s%s%s%s%s%s%s",
		WindowManager::GetInstance().HoldsDeviceResources() ? "overlay " : "",
		FrozenFrame::HoldsDeviceResources() ? "frozen-frame " : "",
		QuadRenderer::HoldsDeviceResources() ? "quads " : "",
		PostChain::HoldsDeviceResources() ? "post-chain " : "",
		SceneUpscale::HoldsDeviceResources() ? "upscale " : "",
		StageDetail::HoldsDeviceResources() ? "stage-detail " : "",
		pooled > 0 ? "rt-pool " : "",
		palettes > 0 ? "palette-textures" : "");

	return text[0] != 0 ? text : "none of the mod's";
}

void LogSwapChain(IDirect3DDevice9* device, const char* when)
{
	IDirect3DSwapChain9* chain = nullptr;
	D3DPRESENT_PARAMETERS real = {};

	if (FAILED(device->GetSwapChain(0, &chain)) || chain == nullptr)
		return;

	const HRESULT read = chain->GetPresentParameters(&real);
	chain->Release();

	if (FAILED(read))
		return;

	LOG("Swap chain %s: %ux%u windowed %d, %u buffer(s), swap effect %d, interval 0x%x, refresh %u, flags 0x%lx", when,
		real.BackBufferWidth, real.BackBufferHeight, real.Windowed, real.BackBufferCount,
		static_cast<int>(real.SwapEffect), real.PresentationInterval, real.FullScreen_RefreshRateInHz,
		static_cast<unsigned long>(real.Flags));
}

HRESULT STDMETHODCALLTYPE HookedReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* presentParameters)
{
	const bool isTrackedDevice = (device == g_device);

	D3DPRESENT_PARAMETERS asked = {};
	ExclusiveSupersample::Translation translation = {};
	const bool tunable = isTrackedDevice && presentParameters != nullptr;

	if (tunable)
	{
		translation = ExclusiveSupersample::Prepare(*presentParameters);
		asked = *presentParameters;
		PresentTuning::Apply(device, *presentParameters);
		Presenter::PrepareParameters(*presentParameters);
	}

	if (isTrackedDevice)
	{
		LOG("Reset requested: %ux%u windowed=%d",
			presentParameters ? presentParameters->BackBufferWidth : 0,
			presentParameters ? presentParameters->BackBufferHeight : 0,
			presentParameters ? presentParameters->Windowed : -1);

		ResetClock::OnResetBegan();
		InterlockedExchange(&g_deviceLost, 1);

		WindowManager::GetInstance().OnDeviceLost();
		AddonManager::OnDeviceLost();
		FrozenFrame::OnDeviceLost();
		QuadRenderer::OnDeviceLost();
		PaletteTexture::OnDeviceLost();
		PostChain::OnDeviceLost();
		SceneUpscale::OnDeviceLost();
		StageCapture::OnDeviceLost();
		RenderTargetPool::OnDeviceLost();
		ScaledTargets::OnDeviceLost();
		CharaSmoothing::OnDeviceLost();
		StageDetail::OnDeviceLost();
		ExclusiveSupersample::OnDeviceLost(device);
		FrameReplay::OnDeviceLost();
		Presenter::OnDeviceLost();
		Overlay12::OnDeviceLost();
		ResetClock::OnModReleased();
	}

	HRESULT result = g_resetHook.Original()(device, presentParameters);

	if (FAILED(result) && tunable && memcmp(&asked, presentParameters, sizeof(asked)) != 0)
	{
		LOG("Reset refused the tuned parameters (0x%08lx), retrying with the game's originals",
			static_cast<unsigned long>(result));

		*presentParameters = asked;
		result = g_resetHook.Original()(device, presentParameters);
	}

	if (isTrackedDevice)
	{
		ResetClock::OnResetReturned(SUCCEEDED(result));

		if (SUCCEEDED(result))
		{
			if (presentParameters != nullptr)
			{
				ExclusiveSupersample::Finish(device, translation, *presentParameters);
				LogSwapChain(device, "after reset");
				g_presentParameters = *presentParameters;
				if (presentParameters->hDeviceWindow != nullptr && IsWindow(presentParameters->hDeviceWindow))
					g_gameProc.hWndGame = presentParameters->hDeviceWindow;
				Presenter::ShowGameItsFormat(*presentParameters, asked.BackBufferFormat);
			}

			InterlockedIncrement(&g_resetGeneration);
			InterlockedExchange(&g_deviceLost, 0);

			WindowManager::GetInstance().OnDeviceReset();
			AddonManager::OnDeviceReset();
			FrozenFrame::OnDeviceReset(device, g_presentParameters.BackBufferWidth,
				g_presentParameters.BackBufferHeight, g_presentParameters.BackBufferFormat);
			if (D3D9On12::IsNative())
			{
				if (!FrameReplay::StartNative(device))
					LOG_WARN("Device hooks: FrameReplay::StartNative failed after reset");
				SyncDrawHooks();
			}
		}
		else
		{
			LOG("Reset failed: 0x%08lx, still held: %s", static_cast<unsigned long>(result),
				HeldDefaultResources());
		}
	}

	return result;
}

bool TargetIsFullFrame(IDirect3DDevice9* device, unsigned& outWidth, unsigned& outHeight,
	bool& outIsBackBuffer)
{
	outWidth = 0;
	outHeight = 0;
	outIsBackBuffer = false;

	IDirect3DSurface9* target = nullptr;
	if (FAILED(device->GetRenderTarget(0, &target)) || target == nullptr)
		return false;

	D3DSURFACE_DESC desc = {};
	const bool described = SUCCEEDED(target->GetDesc(&desc));

	IDirect3DSurface9* backBuffer = nullptr;
	if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer)) &&
		backBuffer != nullptr)
	{
		outIsBackBuffer = target == backBuffer;
		backBuffer->Release();
	}

	const bool scaled = ScaledTargets::IsScaled(target);
	target->Release();

	if (!described)
		return false;

	outWidth = desc.Width;
	outHeight = desc.Height;

	const bool presentSized = desc.Width == g_presentParameters.BackBufferWidth &&
		desc.Height == g_presentParameters.BackBufferHeight;

	const bool referenceSized = desc.Width == kSceneWidth && desc.Height == kSceneHeight;

	return presentSized || referenceSized || scaled;
}

struct ClearSignature
{
	DWORD flags;
	D3DCOLOR color;
	unsigned width;
	unsigned height;
	bool backBuffer;
};

constexpr int kMaxClearSignatures = 16;
constexpr int kClearLearnFrames = 600;

ClearSignature g_clearSeen[kMaxClearSignatures] = {};
int g_clearSeenCount = 0;
int g_clearLearnFrames = 0;

void NoteClear(const ClearSignature& seen)
{
	for (int i = 0; i < g_clearSeenCount; ++i)
	{
		const ClearSignature& known = g_clearSeen[i];
		if (known.flags == seen.flags && known.color == seen.color && known.width == seen.width &&
			known.height == seen.height && known.backBuffer == seen.backBuffer)
		{
			return;
		}
	}

	if (g_clearSeenCount >= kMaxClearSignatures)
		return;

	g_clearSeen[g_clearSeenCount++] = seen;
	LOG("clear: flags 0x%lx colour 0x%08lx target %ux%u%s", seen.flags,
		static_cast<unsigned long>(seen.color), seen.width, seen.height,
		seen.backBuffer ? " (back buffer)" : "");
}

HRESULT STDMETHODCALLTYPE HookedClear(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects,
	DWORD flags, D3DCOLOR color, float z, DWORD stencil)
{
	if (g_inModRender || (g_installed && device != g_device))
		return g_clearHook.Original()(device, count, rects, flags, color, z, stencil);

	const bool recolouring = StageColor::IsEnabled();
	const bool stillLearning = IsLoggerOpen() && g_clearSeenCount < kMaxClearSignatures &&
		g_clearLearnFrames < kClearLearnFrames;

	if (device == g_device && (flags & D3DCLEAR_TARGET) != 0)
	{
		if (count == 0 && (recolouring || stillLearning))
		{
			unsigned width = 0;
			unsigned height = 0;
			bool isBackBuffer = false;
			const bool fullFrame = TargetIsFullFrame(device, width, height, isBackBuffer);

			if (stillLearning)
				NoteClear({ flags, color, width, height, isBackBuffer });

			if (recolouring && fullFrame)
				color = StageColor::GetClearColor();
		}

		if (!recolouring)
			color = BgClear::Behind(color);
	}

	const D3DRECT* const scaledRects = IS_GAME_CALLER() ? ScaledDeviceState::ScaleClearRects(count, rects) : rects;
	DrawTrace::OnClear(device, count, scaledRects, flags, color);

	const HRESULT result = g_clearHook.Original()(device, count, scaledRects, flags, color, z, stencil);
	if (SUCCEEDED(result))
		FrameReplay::OnClear(device, count, scaledRects, flags, color, z, stencil);

	return result;
}

HRESULT STDMETHODCALLTYPE HookedSetTexture(IDirect3DDevice9* device, DWORD stage,
	IDirect3DBaseTexture9* texture)
{
	if (g_inModRender || (g_installed && device != g_device))
		return g_setTextureHook.Original()(device, stage, texture);

	IDirect3DBaseTexture9* bound = texture;

	{
		Profiler::Scope scope(Profiler::Section_DrawModHooks);
		const bool paletteShaped = PaletteTexture::OnSetTexture(device, stage, texture);
		PaletteDrawProbe::OnSetTexture(stage, texture, paletteShaped);
		CleanFrame::OnSetTexture(stage, paletteShaped);
		{
			const ModRenderGuard modRender;
			bound = SceneUpscale::OnSetTexture(device, stage, StageCapture::OnSetTexture(texture));
		}
	}

	Profiler::Scope scope(Profiler::Section_DrawDevice);
	return g_setTextureHook.Original()(device, stage, bound);
}

HRESULT STDMETHODCALLTYPE HookedDrawPrimitive(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
	UINT startVertex, UINT primitiveCount)
{
	if (g_inModRender || (g_installed && device != g_device))
		return g_drawPrimitiveHook.Original()(device, type, startVertex, primitiveCount);

	PaletteDrawProbe::OnDraw();
	DrawTrace::OnDraw(device, "dp", type, primitiveCount);
	if (CleanFrame::SkipsDraw(device))
		return D3D_OK;

	if (PretransformedDraws::Applies())
	{
		return PretransformedDraws::DrawPrimitive(device, type, startVertex, primitiveCount,
			g_drawPrimitiveHook.Original());
	}

	CharaSmoothing::BeforeDraw(device);
	FrameReplay::BeforeUnobservedDraw(_ReturnAddress());
	const HRESULT result = g_drawPrimitiveHook.Original()(device, type, startVertex, primitiveCount);
	FrameReplay::AfterUnobservedDraw(device, _ReturnAddress());
	return result;
}

HRESULT DrawIndexed(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex,
	UINT numVertices, UINT startIndex, UINT primitiveCount)
{
	Profiler::Scope scope(Profiler::Section_DrawDevice);
	return g_drawIndexedPrimitiveHook.Original()(device, type, baseVertexIndex, minVertexIndex, numVertices,
		startIndex, primitiveCount);
}

HRESULT STDMETHODCALLTYPE HookedDrawIndexedPrimitive(IDirect3DDevice9* device,
	D3DPRIMITIVETYPE type, INT baseVertexIndex, UINT minVertexIndex, UINT numVertices,
	UINT startIndex, UINT primitiveCount)
{
	if (g_inModRender || (g_installed && device != g_device))
	{
		return g_drawIndexedPrimitiveHook.Original()(device, type, baseVertexIndex, minVertexIndex,
			numVertices, startIndex, primitiveCount);
	}

	{
		Profiler::Scope scope(Profiler::Section_DrawModHooks);
		PaletteDrawProbe::OnDraw();
		BgVertexProbe::OnDraw(device);
		StageProbe::OnDraw(device, primitiveCount, _ReturnAddress());
		BatchReplay::OnDraw(device);
		FrameReplay::OnDraw(device);
		DrawTrace::OnIndexedDraw(device, type, primitiveCount, baseVertexIndex, minVertexIndex,
			numVertices);

		if (CleanFrame::SkipsDraw(device))
			return D3D_OK;
	}

	if (PretransformedDraws::Applies())
	{
		const HRESULT scaled = PretransformedDraws::DrawIndexedPrimitive(device, type, baseVertexIndex,
			minVertexIndex, numVertices, startIndex, primitiveCount, g_drawIndexedPrimitiveHook.Original());
		TargetDump::AfterDraw(device);
		return scaled;
	}

	CharaSmoothing::BeforeDraw(device);

	const bool smoothed = StageDetail::SmoothReducedComposite(device);
	const StageDetail::IndexedDraw call = { type, baseVertexIndex, minVertexIndex, numVertices, startIndex, primitiveCount };
	StageReplay::BeforeDraw(device, call);
	FrameReplay::BeforeDraw(device, call, _ReturnAddress());
	const HRESULT result = DrawIndexed(device, type, baseVertexIndex, minVertexIndex, numVertices, startIndex,
		primitiveCount);
	FrameReplay::AfterDraw();
	StageReplay::AfterDraw(device);

	if (smoothed)
		StageDetail::EndSmoothing(device);

	StageDetail::OnIndexedDraw(device, { type, baseVertexIndex, minVertexIndex, numVertices, startIndex, primitiveCount },
		g_drawIndexedPrimitiveHook.Original());
	TargetDump::AfterDraw(device);
	return result;
}

HRESULT STDMETHODCALLTYPE HookedDrawPrimitiveUP(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
	UINT primitiveCount, const void* vertexData, UINT stride)
{
	if (g_inModRender || (g_installed && device != g_device))
		return g_drawPrimitiveUPHook.Original()(device, type, primitiveCount, vertexData, stride);

	PaletteDrawProbe::OnDraw();
	DrawTrace::OnDraw(device, "dpup", type, primitiveCount, vertexData, stride);
	if (CleanFrame::SkipsDraw(device))
		return D3D_OK;

	if (PretransformedDraws::Applies())
	{
		return PretransformedDraws::DrawPrimitiveUP(device, type, primitiveCount, vertexData, stride,
			g_drawPrimitiveUPHook.Original());
	}

	CharaSmoothing::BeforeDraw(device);
	const bool recorded = FrameReplay::TryRecordFixedPrimitiveUP(device, type, primitiveCount, vertexData, stride);
	if (!recorded)
		FrameReplay::BeforeUnobservedDraw(_ReturnAddress());
	const HRESULT result = g_drawPrimitiveUPHook.Original()(device, type, primitiveCount, vertexData, stride);
	if (!recorded)
		FrameReplay::AfterUnobservedDraw(device, _ReturnAddress());
	return result;
}

HRESULT STDMETHODCALLTYPE HookedDrawIndexedPrimitiveUP(IDirect3DDevice9* device,
	D3DPRIMITIVETYPE type, UINT minVertexIndex, UINT numVertices, UINT primitiveCount,
	const void* indexData, D3DFORMAT indexFormat, const void* vertexData, UINT stride)
{
	if (g_inModRender || (g_installed && device != g_device))
	{
		return g_drawIndexedPrimitiveUPHook.Original()(device, type, minVertexIndex, numVertices,
			primitiveCount, indexData, indexFormat, vertexData, stride);
	}

	PaletteDrawProbe::OnDraw();
	DrawTrace::OnDraw(device, "dipup", type, primitiveCount, vertexData, stride, numVertices);
	if (CleanFrame::SkipsDraw(device))
		return D3D_OK;

	if (PretransformedDraws::Applies())
	{
		return PretransformedDraws::DrawIndexedPrimitiveUP(device, type, minVertexIndex, numVertices,
			primitiveCount, indexData, indexFormat, vertexData, stride, g_drawIndexedPrimitiveUPHook.Original());
	}

	CharaSmoothing::BeforeDraw(device);
	FrameReplay::BeforeUnobservedDraw(_ReturnAddress());
	const HRESULT result = g_drawIndexedPrimitiveUPHook.Original()(device, type, minVertexIndex, numVertices,
		primitiveCount, indexData, indexFormat, vertexData, stride);
	FrameReplay::AfterUnobservedDraw(device, _ReturnAddress());
	return result;
}

constexpr int kOverlayRetryFrames = 120;
constexpr int kOverlayRetryAttempts = 10;

int g_overlayRetryIn = kOverlayRetryFrames;
int g_overlayAttempts = 0;

HWND ResolveGameWindow(IDirect3DDevice9* device)
{
	if (g_gameProc.hWndGame != nullptr && IsWindow(g_gameProc.hWndGame))
		return g_gameProc.hWndGame;

	uint32_t handle = 0;

	if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kWindowHandle)), handle) &&
		handle != 0)
	{
		const HWND window = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
		if (IsWindow(window))
			return window;
	}

	D3DDEVICE_CREATION_PARAMETERS creation = {};

	if (SUCCEEDED(device->GetCreationParameters(&creation)) && creation.hFocusWindow != nullptr &&
		IsWindow(creation.hFocusWindow))
	{
		return creation.hFocusWindow;
	}

	if (g_presentParameters.hDeviceWindow != nullptr && IsWindow(g_presentParameters.hDeviceWindow))
		return g_presentParameters.hDeviceWindow;

	return nullptr;
}

void RetryOverlay(IDirect3DDevice9* device)
{
	WindowManager& manager = WindowManager::GetInstance();

	if (manager.IsInitialized() || g_overlayAttempts >= kOverlayRetryAttempts)
		return;

	if (--g_overlayRetryIn > 0)
		return;

	g_overlayRetryIn = kOverlayRetryFrames;
	++g_overlayAttempts;

	const HWND window = ResolveGameWindow(device);

	LOG("The overlay is not up, attempt %d of %d with window 0x%p", g_overlayAttempts,
		kOverlayRetryAttempts, static_cast<void*>(window));

	if (window == nullptr)
		return;

	g_gameProc.hWndGame = window;
	manager.Initialize(window, device);
}

constexpr int kMaxForegroundAddonSkips = 3;
constexpr DWORD kMaxForegroundSkipMs = 50;
int g_addonSkippedPresents = 0;
DWORD g_lastPresentedTick = 0;

bool IsFastForwardingUnseen()
{
	return BackgroundPriority::IsRaised() && SpectatorCatchUp::IsCatchingUp();
}

bool ShouldSkipPresent()
{
	if (IsFastForwardingUnseen())
	{
		g_addonSkippedPresents = 0;
		return true;
	}

	if (!AddonManager::SkipPresent())
	{
		g_addonSkippedPresents = 0;
		return false;
	}

	if (BackgroundPriority::IsRaised())
		return true;

	const DWORD now = GetTickCount();

	// Never starve foreground Present: continuous skipping leaves the scene fade-in stuck black
	// and can trigger D3D9 device resets during long mid-match catch-ups.
	if (g_lastPresentedTick == 0 || g_addonSkippedPresents >= kMaxForegroundAddonSkips ||
		now - g_lastPresentedTick >= kMaxForegroundSkipMs)
	{
		g_addonSkippedPresents = 0;
		return false;
	}

	++g_addonSkippedPresents;
	return true;
}

void ReportModWork(const LARGE_INTEGER& start)
{
	static LARGE_INTEGER frequency = {};

	if (frequency.QuadPart == 0)
		QueryPerformanceFrequency(&frequency);

	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);

	NetLink::OnPresent((now.QuadPart - start.QuadPart) * 1000000 / frequency.QuadPart);
}

IDirect3DDevice9* ReadGameD3dDevice()
{
	if (Standby::IsOn())
		return nullptr;

	const uintptr_t objectSlot = RvaToAddress(GameOffsets::kD3dObject);
	uint32_t objectAddress = 0;

	if (objectSlot == 0 || !TryReadDword(reinterpret_cast<const void*>(objectSlot), objectAddress) ||
		objectAddress == 0)
	{
		return nullptr;
	}

	uint32_t deviceAddress = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(static_cast<uintptr_t>(objectAddress) +
		GameOffsets::kD3dDevice), deviceAddress) || deviceAddress == 0)
	{
		return nullptr;
	}

	return reinterpret_cast<IDirect3DDevice9*>(static_cast<uintptr_t>(deviceAddress));
}

void Adopt(IDirect3DDevice9* device)
{
	if (device == nullptr)
		return;

	IDirect3DDevice9* const gameDevice = ReadGameD3dDevice();
	if (gameDevice != nullptr && device != gameDevice)
		return;

	if (InterlockedExchange(&g_watching, 0) == 0)
		return;

	D3DPRESENT_PARAMETERS parameters = {};
	IDirect3DSwapChain9* chain = nullptr;

	if (SUCCEEDED(device->GetSwapChain(0, &chain)) && chain != nullptr)
	{
		chain->GetPresentParameters(&parameters);
		chain->Release();
	}

	D3DDEVICE_CREATION_PARAMETERS creation = {};
	HWND window = parameters.hDeviceWindow;

	if (SUCCEEDED(device->GetCreationParameters(&creation)) && creation.hFocusWindow != nullptr)
		window = creation.hFocusWindow;

	BootTrace("the game's device 0x%p reached the watched Present, so the mod takes it over there "
		"(window 0x%p, %ux%u, windowed %d)", static_cast<void*>(device), static_cast<void*>(window),
		parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.Windowed);

	DeviceHooks::Install(device, parameters, window);
}

HRESULT PresentToScreen(IDirect3DDevice9* device, const RECT* sourceRect, const RECT* destRect,
	HWND destWindowOverride, const RGNDATA* dirtyRegion)
{
	if (device == g_device && D3D9On12::IsNative())
	{
		if (!FrameReplay::IsActive() && InterlockedCompareExchange(&g_deviceLost, 0, 0) == 0)
		{
			if (FrameReplay::StartNative(device))
				SyncDrawHooks();
		}

		uint32_t serial = 0;
		ID3D12Resource* const picture = FrameReplay::CurrentPicture(serial);
		if (picture != nullptr)
			Presenter::PresentNative(picture, serial, g_presentParameters, ResolveGameWindow(device));

		return D3D_OK;
	}

	if (device == g_device && Presenter::Present(device, g_presentParameters, ResolveGameWindow(device)))
		return D3D_OK;

	return g_presentHook.Original()(device, sourceRect, destRect, destWindowOverride, dirtyRegion);
}

HRESULT PresentOnStandby(IDirect3DDevice9* device, const RECT* sourceRect, const RECT* destRect,
	HWND destWindowOverride, const RGNDATA* dirtyRegion)
{
	if (device == g_device)
	{
		Standby::OnFrame();
		UpdateInstall::OnFrame();
		if (D3D9On12::IsNative())
			FrameReplay::OnFrame();
		RetryOverlay(device);
		const bool recordingOverlay = Overlay12::BeginFrame(device, g_presentParameters.BackBufferWidth,
			g_presentParameters.BackBufferHeight);
		WindowManager::GetInstance().Render();
		if (recordingOverlay)
			Overlay12::EndFrame();
	}

	const HRESULT result = PresentToScreen(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

	if (device == g_device && result == D3DERR_DEVICELOST)
		InterlockedExchange(&g_deviceLost, 1);

	return result;
}

void SyncDrawHooks()
{
	const bool needSetTexture = g_modVals.showLegacyPalettes || CleanFrame::IsActive() ||
		StageCapture::IsActive() || SceneUpscale::IsActive() || PaletteDrawProbe::IsCapturing();

	if (needSetTexture != g_setTextureActive)
	{
		g_setTextureActive = needSetTexture;
		g_setTextureHook.SetEnabled(needSetTexture);
	}

	const bool needDraws = ScaledTargets::IsActive() || CharaSmoothing::IsActive() || CleanFrame::IsActive() ||
		DrawTrace::IsActive() || TargetDump::IsActive() || BgVertexProbe::IsActive() ||
		PaletteDrawProbe::IsCapturing() || StageProbe::IsActive() || StageReplay::IsActive() || BatchReplay::IsActive() ||
		FrameReplay::IsActive();

	if (needDraws != g_drawsActive)
	{
		g_drawsActive = needDraws;
		g_drawPrimitiveHook.SetEnabled(needDraws);
		g_drawIndexedPrimitiveHook.SetEnabled(needDraws);
		g_drawPrimitiveUPHook.SetEnabled(needDraws);
		g_drawIndexedPrimitiveUPHook.SetEnabled(needDraws);
	}

	const bool needClear = StageColor::IsEnabled() || BgClear::IsActive() || ScaledTargets::IsActive() ||
		DrawTrace::IsActive() || FrameReplay::IsActive() || (IsLoggerOpen() && g_clearSeenCount < kMaxClearSignatures &&
		g_clearLearnFrames < kClearLearnFrames);

	if (needClear != g_clearActive)
	{
		g_clearActive = needClear;
		g_clearHook.SetEnabled(needClear);
	}

	const bool needCopies = ScaledTargets::IsActive() || DrawTrace::IsActive() || FrameReplay::IsActive();
	if (needCopies != g_copiesActive)
	{
		g_copiesActive = needCopies;
		ScaledDeviceState::WatchCopies(needCopies);
	}
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDirect3DDevice9* device, const RECT* sourceRect,
	const RECT* destRect, HWND destWindowOverride, const RGNDATA* dirtyRegion)
{
	if (g_installed && device != g_device)
		return g_presentHook.Original()(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

	InterlockedIncrement(&g_presentCount);
	ThreadRole::Mark(ThreadRole::Role_Render);

	if (!g_installed)
		Adopt(device);

	LARGE_INTEGER modStart = {};
	QueryPerformanceCounter(&modStart);

	if (device == g_device && InterlockedCompareExchange(&g_deviceLost, 0, 0) != 0)
	{
		ReportModWork(modStart);

		const HRESULT lost = PresentToScreen(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

		if (lost != D3DERR_DEVICELOST && (!D3D9On12::IsNative() || FrameReplay::IsActive()))
			InterlockedExchange(&g_deviceLost, 0);

		Profiler::EndPresentFrame();
		SpikeWatch::OnPresent();
		return lost;
	}

	if (Standby::IsOn())
		return PresentOnStandby(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

	DrawTrace::OnPresentBegin(sourceRect, destRect);
	CleanFrame::OnPresentBegin();
	TargetDump::OnPresent(device);
	GraphicsWrapper::Detect(device);
	Modules::Run(Modules::Group_PresentBegin, device);

	if (device == g_device)
	{
		if (g_clearLearnFrames < kClearLearnFrames)
			++g_clearLearnFrames;

		KeepCrashHandler();
		Modules::Run(Modules::Group_Frame, device);
		Modules::Run(Modules::Group_Replay, device);

		RetryOverlay(device);
		WindowManager::GetInstance().PollHotkeys();

		const bool stepped = FrameStepper::ConsumeSteppedFlag();
		const bool frozenBeforeOverlay = FrameStepper::NeedsFrozenFrameReplay();

		{
			Profiler::Scope scope(Profiler::Section_PresentFrozenFrame);

			if (frozenBeforeOverlay)
			{
				if (stepped || !FrozenFrame::IsValid())
					FrozenFrame::Capture(device);
				else
					FrozenFrame::Draw(device);
			}
			else if (FrozenFrame::IsValid())
			{
				FrozenFrame::Invalidate();
			}
		}

		{
			const ModRenderGuard modRender;

			if (Features::IsLoaded(FeatureCatalog::Id_Graphics))
				PostChain::Apply(device);
		}

		FrameReplay::OnFrame();

		{
			const ModRenderGuard modRender;
			const bool recordingOverlay = Overlay12::BeginFrame(device, g_presentParameters.BackBufferWidth,
				g_presentParameters.BackBufferHeight);

			{
				Profiler::Scope scope(Profiler::Section_PresentMeterHud);

				ScreenDirector::Render(device);

				if (QuadRenderer::Begin(device))
				{
					Modules::Run(Modules::Group_Hud, device);
					QuadRenderer::End();
				}
			}

			{
				Profiler::Scope scope(Profiler::Section_PresentOverlay);
				WindowManager::GetInstance().Render();
			}

			if (recordingOverlay)
				Overlay12::EndFrame();
		}

		if (!frozenBeforeOverlay && FrameStepper::NeedsFrozenFrameReplay() && !FrozenFrame::IsValid())
			FrameStepper::RequestStep(1);
	}

	Modules::Run(Modules::Group_Input, device);
	Modules::Run(Modules::Group_Palette, device);
	Modules::Run(Modules::Group_Share, device);
	Modules::Run(Modules::Group_Tail, device);

	HRESULT result = D3D_OK;

	if (device == g_device)
		ReportModWork(modStart);

	DrawTrace::OnPresentEnd();
	CleanFrame::OnPresent();
	CharaSmoothing::OnPresent();

	if (device == g_device && ShouldSkipPresent())
	{
		Profiler::EndPresentFrame();
		SpikeWatch::OnPresent();
		return D3D_OK;
	}

	if (device == g_device)
	{
		ExclusiveSupersample::BeginPresent(device);
		DisplaySync::OnPresenting();
	}

	{
		Profiler::Scope scope(Profiler::Section_PresentDevice);
		const bool watching = SpikeWatch::IsActive();
		const int64_t presentStart = watching ? Profiler::Now() : 0;
		result = PresentToScreen(device, sourceRect, destRect, destWindowOverride, dirtyRegion);

		if (watching)
			SpikeWatch::Add(SpikeReport::Cost_PresentWait, Profiler::Now() - presentStart);
	}

	if (device == g_device)
	{
		g_addonSkippedPresents = 0;
		g_lastPresentedTick = GetTickCount();
		ExclusiveSupersample::EndPresent(device);
		ResetClock::OnPresented();
		DisplaySync::OnPresented();

		if (result == D3DERR_DEVICELOST)
			InterlockedExchange(&g_deviceLost, 1);

		Profiler::EndPresentFrame();
		SpikeWatch::OnPresent();
		SyncDrawHooks();
	}

	return result;
}

template <typename Fn, typename Handler>
bool HookVTableEntry(void** vtable, int index, GameHook<Fn>& hook, Handler handler)
{
	if (vtable == nullptr || !IsReadableMemory(vtable + index, sizeof(void*)))
	{
		LOG("Device hooks: '%s' skipped, slot %d of vtable 0x%p is not readable", hook.Label(), index,
			static_cast<void*>(vtable));

		return false;
	}

	void* const target = vtable[index];

	if (target == nullptr || !IsReadableMemory(target, 1))
	{
		LOG("Device hooks: '%s' skipped, slot %d holds 0x%p", hook.Label(), index, target);
		return false;
	}

	if (hook.IsLive() && hook.Target() == target)
		return true;

	return hook.Install(target, handler);
}

}

namespace {

void HookDrawing(IDirect3DDevice9* device, void** vtable)
{
	HookVTableEntry(vtable, kSetTextureIndex, g_setTextureHook, &HookedSetTexture);

	HookVTableEntry(vtable, kClearIndex, g_clearHook, &HookedClear);

	HookVTableEntry(vtable, kDrawPrimitiveIndex, g_drawPrimitiveHook, &HookedDrawPrimitive);
	HookVTableEntry(vtable, kDrawIndexedPrimitiveIndex, g_drawIndexedPrimitiveHook, &HookedDrawIndexedPrimitive);
	HookVTableEntry(vtable, kDrawPrimitiveUPIndex, g_drawPrimitiveUPHook, &HookedDrawPrimitiveUP);
	HookVTableEntry(vtable, kDrawIndexedPrimitiveUPIndex, g_drawIndexedPrimitiveUPHook, &HookedDrawIndexedPrimitiveUP);
	TextureLocks::AttachDevice(device, vtable);
	SpikeWatch::AttachDevice(device, vtable);
}

void AttachRendering(IDirect3DDevice9* device)
{
	BgGrade::Initialize();
	BgGrade::Attach(device);

	RenderTargetPool::Attach(device);
	ScaledTargets::Attach(device);
	PretransformedDraws::Attach(device);
}

}

bool DeviceHooks::Install(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& presentParameters, HWND focusWindow)
{
	LOG("Device hooks: asked to install on device 0x%p, window 0x%p", static_cast<void*>(device),
		static_cast<void*>(focusWindow));

	if (g_installed)
	{
		if (device != g_device)
		{
			LOG("Device hooks: ignoring secondary device 0x%p while tracking game device 0x%p",
				static_cast<void*>(device), static_cast<void*>(g_device));
			return false;
		}

		g_presentParameters = presentParameters;
		return true;
	}

	if (device == nullptr)
		return false;

	g_device = device;
	g_presentParameters = presentParameters;

	if (focusWindow != nullptr)
		g_gameProc.hWndGame = focusWindow;

	if (!IsReadableMemory(device, sizeof(void*)))
	{
		LOG("Device hooks: device 0x%p is not readable, no device hooks installed",
			static_cast<void*>(device));

		return false;
	}

	void** vtable = *reinterpret_cast<void***>(device);

	if (vtable == nullptr
		|| !IsReadableMemory(vtable, (kDrawIndexedPrimitiveUPIndex + 1) * sizeof(void*)))
	{
		LOG("Device hooks: vtable 0x%p of device 0x%p is too short or unreadable, no device hooks "
			"installed", static_cast<void*>(vtable), static_cast<void*>(device));

		return false;
	}

	const bool reset = HookVTableEntry(vtable, kResetIndex, g_resetHook, &HookedReset);
	const bool present = HookVTableEntry(vtable, kPresentIndex, g_presentHook, &HookedPresent);

	if (!Standby::IsOn() || D3D9On12::IsNative())
		HookDrawing(device, vtable);

	if (!reset || !present)
	{
		LOG("Device hook installation incomplete (reset=%d present=%d)", reset, present);
		return false;
	}

	if (!Standby::IsOn())
		AttachRendering(device);

	if (D3D9On12::IsNative())
	{
		if (!FrameReplay::StartNative(device))
			LOG_WARN("Device hooks: FrameReplay::StartNative failed at install");
	}

	if (!Standby::IsOn() || D3D9On12::IsNative())
		SyncDrawHooks();

	LogSwapChain(device, "at install");
	g_installed = true;
	LOG("Device hooks installed on device 0x%p, window 0x%p", (void*)device, (void*)g_gameProc.hWndGame);

	PaletteTexture::LearnVTables(device);
	WindowManager::GetInstance().Initialize(g_gameProc.hWndGame, device);
	FrozenFrame::OnDeviceReset(device, g_presentParameters.BackBufferWidth,
		g_presentParameters.BackBufferHeight, g_presentParameters.BackBufferFormat);
	return true;
}

bool DeviceHooks::WatchPresent(void* present)
{
	if (g_installed || present == nullptr || !IsReadableMemory(present, 1))
		return false;

	if (!g_presentHook.IsLive() && !g_presentHook.Install(present, &HookedPresent))
		return false;

	InterlockedExchange(&g_watching, 1);
	return true;
}

bool DeviceHooks::IsInstalled()
{
	return g_installed;
}

unsigned long DeviceHooks::PresentCount()
{
	return static_cast<unsigned long>(InterlockedCompareExchange(&g_presentCount, 0, 0));
}

bool DeviceHooks::IsDeviceUsable()
{
	return InterlockedCompareExchange(&g_deviceLost, 0, 0) == 0;
}

unsigned long DeviceHooks::ResetGeneration()
{
	return static_cast<unsigned long>(InterlockedCompareExchange(&g_resetGeneration, 0, 0));
}

IDirect3DDevice9* DeviceHooks::GetDevice()
{
	return g_device;
}

float DeviceHooks::GetOverlayScale()
{
	static float cached = 1.0f;
	static DWORD cachedTick = 0;

	const DWORD now = GetTickCount();
	if (cachedTick != 0 && now - cachedTick < 200)
		return cached;

	cachedTick = now;
	cached = 1.0f;

	if (g_presentParameters.BackBufferWidth == 0 || g_gameProc.hWndGame == nullptr)
		return cached;

	RECT client = {};
	if (!GetClientRect(g_gameProc.hWndGame, &client) || client.right <= 0)
		return cached;

	cached = static_cast<float>(g_presentParameters.BackBufferWidth) /
		static_cast<float>(client.right);

	if (!(cached > 0.1f) || cached > 8.0f)
		cached = 1.0f;

	return cached;
}

const D3DPRESENT_PARAMETERS& DeviceHooks::GetPresentParameters()
{
	return g_presentParameters;
}
