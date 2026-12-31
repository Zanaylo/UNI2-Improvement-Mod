#include "D3D9/Draw/TextureGraveyard.h"
#include "Overlay/Framework/WindowManager.h"

#include "Addons/AddonManager.h"
#include "Overlay/Hud/Toast.h"
#include "Overlay/Rml/RmlHost.h"
#include "Core/Input/WindowMessages.h"

#include "Core/Input/KeyboardCapture.h"
#include "Core/Boot/ProcessTuning.h"
#include "Network/NetLink.h"
#include "Core/info.h"
#include "Core/Config/Features.h"
#include "Core/Config/Hotkeys.h"
#include "Core/Harness/CleanFrame.h"
#include "Game/Menus/BattleCockpit.h"
#include "Core/Config/interfaces.h"
#include "Core/Input/PadInput.h"
#include "Core/Input/PointerRule.h"
#include "Core/Input/WindowsPointer.h"
#include "Core/Config/keycodes.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Overlay12/OverlayCompositor.h"
#include "Core/Boot/Standby.h"
#include "D3D9/Device/ResetClock.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Battle/GameRestart.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/OnlineState.h"
#include "Network/OnlineTrainingBattle.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Stages/StageCamera.h"
#include "Hooks/InputLatency.h"
#include "Hooks/InputProbe.h"
#include "Core/Boot/LifecycleWatchdog.h"
#include "Overlay/Framework/DropRouter.h"
#include "Overlay/Framework/FileDrop.h"
#include "Overlay/Hud/FrameMeterHud.h"
#include "Overlay/Hud/NotificationBar.h"
#include "Overlay/Hud/SubtitleHud.h"
#include "Overlay/Windows/HitboxOverlay.h"
#include "D3D9/Device/GraphicsWrapper.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/OverlayFont.h"
#include "Palette/NetworkPick.h"
#include "Palette/PaletteChoice.h"
#include "Palette/RoomPalette.h"
#include "Training/CharacterDraw.h"
#include "Training/Meter/FrameMeter.h"
#include "Training/FrameStepper.h"
#include "Training/Meter/InputLagMeter.h"
#include "Training/SaveStates/SaveStateSlots.h"
#include "Training/SaveStates/TrainingSaveStates.h"
#include "Web/UpdateCheck.h"

#include <backends/imgui_impl_dx9.h>
#include <backends/imgui_impl_win32.h>
#include <imgui.h>
#include <imgui_internal.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

constexpr float kReferenceFontSize = 13.0f;
constexpr DWORD kFocusRecheckMs = 250;
constexpr DWORD kFocusEvidenceMs = 1000;
constexpr DWORD kGateReportMs = 1000;
constexpr DWORD kMouseReportMs = 1000;
constexpr DWORD kRestoreRetryMs = 2000;
constexpr DWORD kStreamerUnlockMs = 1500;
constexpr int kStreamerUnlockPresses = 4;

WNDPROC g_originalWndProc = nullptr;
int g_streamerPresses = 0;
DWORD g_streamerLastPress = 0;

void RestartFromHotkey()
{
	if (GameRestart::IsPending())
		return;

	if (!GameRestart::SoftReset())
	{
		NotificationBar::Add("The game can't restart right now: %s.", GameRestart::StatusText());
		return;
	}

	NotificationBar::Add("Restarting the game.");
}

void StepNetworkPalette(int steps)
{
	NetworkPick::Pick pick = {};

	if (!RoomPalette::Step(steps) || !NetworkPick::Recall(pick))
		return;

	NotificationBar::Add("Network palette: %s", pick.file[0] != '\0' ? pick.file : "the game colour");
}

void StepPalette(int steps)
{
	if (SceneWatch::Current() == GameOffsets::kSceneNetwork)
	{
		StepNetworkPalette(steps);
		return;
	}

	PaletteChoice::Step(PaletteChoice::LocalPlayer(), steps);
}

bool IsFocusEvidence(UINT message)
{
	switch (message)
	{
	case WM_KEYDOWN: case WM_KEYUP:
	case WM_SYSKEYDOWN: case WM_SYSKEYUP:
	case WM_CHAR:
	case WM_SETFOCUS:
		return true;
	default:
		return false;
	}
}

bool ButtonIsDown(int virtualKey)
{
	return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

bool ForegroundIsThisProcess()
{
	const HWND foreground = GetForegroundWindow();

	if (foreground == nullptr)
		return false;

	DWORD process = 0;
	GetWindowThreadProcessId(foreground, &process);
	return process == GetCurrentProcessId();
}

void NoteKeyDown(UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message != WM_KEYDOWN && message != WM_SYSKEYDOWN)
		return;

	if ((lParam & (1 << 30)) != 0)
		return;

	NoteHotkeyMessage(static_cast<int>(wParam));
}

bool WantsTextInputThisFrame()
{
	const ImGuiContext* const context = ImGui::GetCurrentContext();
	if (context != nullptr && context->WantTextInputNextFrame == 1)
		return true;

	return ImGui::GetIO().WantTextInput;
}

LRESULT CALLBACK ModWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	WindowsPointer::OnWindowMessage();

	bool handled = false;
	const LRESULT result = WindowManager::GetInstance().HandleWindowMessage(window, message, wParam, lParam, handled);

	if (handled)
		return result;

	if (g_originalWndProc != nullptr)
		return CallWindowProcA(g_originalWndProc, window, message, wParam, lParam);

	return DefWindowProcA(window, message, wParam, lParam);
}

}

WindowManager& WindowManager::GetInstance()
{
	static WindowManager instance;
	return instance;
}

bool WindowManager::Initialize(HWND window, IDirect3DDevice9* device)
{
	if (m_initialized)
		return true;

	if (window == nullptr || device == nullptr)
	{
		LOG("WindowManager::Initialize failed: window=0x%p device=0x%p", (void*)window, (void*)device);
		return false;
	}

	m_window = window;
	m_device = device;
	m_blockGameMouse = g_modVals.blockGameMouse;
	m_swappedButtons = GetSystemMetrics(SM_SWAPBUTTON) != 0;

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

	OverlayFont::Load();

	ImGui::StyleColorsDark();
	ModStyle::Apply(ImGui::GetStyle());
	m_fontScale = ImGui::GetStyle().FontScaleMain;
	m_baseStyle = ImGui::GetStyle();
	m_appliedScale = 0.0f;

	if (!ImGui_ImplWin32_Init(window))
	{
		LOG("ImGui_ImplWin32_Init failed");
		ImGui::DestroyContext();
		return false;
	}

	if (!ImGui_ImplDX9_Init(device))
	{
		LOG("ImGui_ImplDX9_Init failed");
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		return false;
	}

	m_deviceObjectsValid = true;
	m_container = std::make_unique<WindowContainer>();
	AddonManager::SetDeviceContext(window, device);

	InstallWindowProc(window);
	ProcessTuning::SetWindow(window);

	m_hasFocus = ForegroundIsThisProcess();
	SetHotkeyFocus(m_hasFocus);
	m_focusCheckedAt = GetTickCount();
	m_initialized = true;

	NotificationBar::Add("%s %s%s loaded (press %s to open the main window)", UNI2_IM_NAME,
		UNI2_IM_VERSION, UNI2_IM_BUILD_TAG, GetNameFromVirtualKey(g_modVals.toggleOverlayKey));

	LOG("WindowManager initialized (ImGui %s), window 0x%p, root 0x%p, foreground 0x%p (%s)",
		IMGUI_VERSION, (void*)window, (void*)GetAncestor(window, GA_ROOT),
		(void*)GetForegroundWindow(), m_hasFocus ? "this process" : "another process");
	return true;
}

void WindowManager::Shutdown()
{
	if (!m_initialized)
		return;

	StageCamera::SetActive(false);

	InputLagMeter::Shutdown();
	InputLatency::Shutdown();
	FrameMeter::ShutdownTrace();
	ProcessTuning::Shutdown();

	RemoveWindowProc();

	m_container.reset();

	RmlHost::Shutdown();
	Overlay12::InvalidateImGuiTextures();
	ImGui_ImplDX9_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	m_initialized = false;
	m_deviceObjectsValid = false;
	m_device = nullptr;
	m_window = nullptr;
}

void WindowManager::InstallWindowProc(HWND window)
{
	g_originalWndProc = reinterpret_cast<WNDPROC>(
		SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&ModWindowProc)));

	m_originalWndProc = g_originalWndProc;
	FileDrop::Attach(window);
	LOG("Window procedure installed (original 0x%p)", (void*)g_originalWndProc);
}

void WindowManager::RemoveWindowProc()
{
	if (m_window == nullptr || m_originalWndProc == nullptr)
		return;

	SetWindowLongPtrA(m_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(m_originalWndProc));
	g_originalWndProc = nullptr;
	m_originalWndProc = nullptr;
}

LRESULT WindowManager::HandleWindowMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, bool& outHandled)
{
	outHandled = false;

	if (message == WM_DESTROY && window == m_window)
		LifecycleWatchdog::OnGameWindowClosing();

	InputProbe::CountWindowMessage(message);
	ObserveFocus(message, wParam);
	NoteKeyDown(message, wParam, lParam);

	if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) &&
		static_cast<int>(wParam) == g_modVals.toggleOverlayKey)
		m_toggleMessaged = true;

	if (!m_initialized)
		return 0;

	if (StageCamera::IsActive())
	{
		if (message == WM_MOUSEWHEEL)
		{
			StageCamera::AddWheel(GET_WHEEL_DELTA_WPARAM(wParam));
			outHandled = true;
			return 0;
		}
		if (message == WM_SETCURSOR)
		{
			SetCursor(nullptr);
			outHandled = true;
			return TRUE;
		}
		if (WindowMessages::IsKeyboardMessage(message) || WindowMessages::IsMouseMessage(message))
		{
			outHandled = true;
			return 1;
		}
	}

	if (FileDrop::Handle(message, wParam))
	{
		outHandled = true;
		return 0;
	}

	if (AddonManager::OnWndProc(window, message, wParam, lParam))
	{
		outHandled = true;
		return 1;
	}

	const LPARAM backBufferLParam = WindowMessages::HasClientMousePosition(message) ? ScaleMousePosition(lParam) : lParam;

	if (m_overlayActive)
		ImGui_ImplWin32_WndProcHandler(window, message, wParam, backBufferLParam);

	const bool overlayHasMouse = m_overlayActive && ImGui::GetIO().WantCaptureMouse;

	if (!g_modVals.streamerMode && RmlHost::HandleMessage(window, message, wParam, backBufferLParam, overlayHasMouse))
	{
		outHandled = true;
		return 1;
	}

	if (m_blockGameMouse && WindowMessages::IsMouseMessage(message))
	{
		outHandled = true;
		return 1;
	}

	if (KeyboardCapture::HoldsKeyboard() && WindowMessages::IsKeyboardMessage(message))
	{
		outHandled = true;
		return 1;
	}

	if (!m_overlayActive)
		return 0;

	const ImGuiIO& io = ImGui::GetIO();

	if (io.WantCaptureMouse && message == WM_SETCURSOR)
	{
		outHandled = true;
		return 1;
	}

	if (io.WantCaptureMouse && WindowMessages::IsMouseMessage(message))
	{
		outHandled = true;
		return 1;
	}

	return 0;
}

bool WindowManager::WantsInputCapture() const
{
	if (!m_initialized || !m_overlayActive)
		return false;

	const ImGuiIO& io = ImGui::GetIO();
	return io.WantCaptureKeyboard || io.WantCaptureMouse;
}

bool WindowManager::WantsKeyboardCapture() const
{
	if (!m_initialized || !m_overlayActive)
		return false;

	return ImGui::GetIO().WantCaptureKeyboard;
}

void WindowManager::ObserveFocus(UINT message, WPARAM wParam)
{
	if (message == WM_ACTIVATEAPP)
	{
		m_focusFromSystem = true;
		m_hasFocus = wParam != 0;
		SetHotkeyFocus(m_hasFocus);
		ResetClock::OnFocus(m_hasFocus);

		if (!m_hasFocus)
			m_focusEvidenceAt.store(0, std::memory_order_relaxed);

		ProcessTuning::Reassert();
		NetLink::NoteFocusChange(m_hasFocus);
		return;
	}

	if (message == WM_KILLFOCUS)
	{
		m_focusEvidenceAt.store(0, std::memory_order_relaxed);
		return;
	}

	if (message == WM_SETFOCUS)
		ProcessTuning::Reassert();

	if (IsFocusEvidence(message))
		NoteFocusEvidence();
}

void WindowManager::NoteFocusEvidence()
{
	m_focusEvidenceAt.store(NonZeroTick(), std::memory_order_relaxed);

	if (m_hasFocus)
		return;

	m_hasFocus = true;
	SetHotkeyFocus(true);
	LOG("WindowManager: a key reached the game window while the system reported another window in "
		"front, so the game counts as focused");
}

bool WindowManager::FocusEvidenceIsFresh(DWORD now) const
{
	const DWORD at = m_focusEvidenceAt.load(std::memory_order_relaxed);

	return at != 0 && now - at < kFocusEvidenceMs;
}

void WindowManager::WatchWindowProc()
{
	if (m_window == nullptr)
		return;

	const LONG_PTR current = GetWindowLongPtrA(m_window, GWLP_WNDPROC);

	m_windowProcMine = current == reinterpret_cast<LONG_PTR>(&ModWindowProc);

	if (m_windowProcMine || m_windowProcWarned)
		return;

	m_windowProcWarned = true;
	LOG("WindowManager: the window procedure is now 0x%p instead of the mod's, so something else "
		"took it after the mod did", reinterpret_cast<void*>(current));
}

bool WindowManager::LooksFocused(DWORD now) const
{
	if (FocusEvidenceIsFresh(now))
		return true;

	if (m_focusFromSystem && m_hasFocus)
		return true;

	return ForegroundIsThisProcess();
}

void WindowManager::ReportHotkeyGate(DWORD now)
{
	if (!IsLoggerOpen() || m_overlayActive || now - m_gateReportedAt < kGateReportMs)
		return;

	m_gateReportedAt = now;

	const int key = g_modVals.toggleOverlayKey;

	LOG_DEBUG("[Hotkeys] focus=%d poll=%d activation=%s keyEvidence=%d foreground=0x%p(%s) capture=%d "
		"%s seenByPoll=%d seenByMessage=%d wndproc=%s",
		m_hasFocus ? 1 : 0, ForegroundIsThisProcess() ? 1 : 0,
		m_focusFromSystem ? (m_hasFocus ? "active" : "inactive") : "never seen",
		FocusEvidenceIsFresh(now) ? 1 : 0,
		static_cast<void*>(GetForegroundWindow()), ForegroundIsThisProcess() ? "ours" : "other",
		KeyboardCapture::HoldsKeyboard() ? 1 : 0,
		GetNameFromVirtualKey(key), m_togglePolled ? 1 : 0, m_toggleMessaged ? 1 : 0,
		m_windowProcMine ? "the mod's" : "taken");

	m_togglePolled = false;
	m_toggleMessaged = false;
}

void WindowManager::RefreshFocus()
{
	const DWORD now = GetTickCount();

	if (now - m_focusCheckedAt < kFocusRecheckMs)
		return;

	m_focusCheckedAt = now;

	WatchWindowProc();

	const bool focused = LooksFocused(now);

	SetHotkeyFocus(focused);
	ReportHotkeyGate(now);

	if (focused == m_hasFocus)
		return;

	m_hasFocus = focused;
	LOG("WindowManager: %s", focused ? "the game is in front" : "another program is in front");
}

void WindowManager::RestoreDeviceObjects()
{
	const DWORD now = GetTickCount();

	if (m_deviceObjectsValid || now - m_restoreTriedAt < kRestoreRetryMs)
		return;

	m_restoreTriedAt = now;

	if (m_device == nullptr || m_device->TestCooperativeLevel() != D3D_OK)
		return;

	m_deviceObjectsValid = ImGui_ImplDX9_CreateDeviceObjects();

	LOG("WindowManager: overlay device objects %s", m_deviceObjectsValid ? "restored" :
		"still could not be created");
}

void WindowManager::OpenUpdateNotifier()
{
	if (m_container == nullptr)
		return;

	IWindow* const window = m_container->GetWindow(WindowType_UpdateNotifier);

	if (window != nullptr)
		window->Open();
}

void WindowManager::AnnounceUpdate()
{
	if (m_updateAnnounced || g_modVals.streamerMode || !UpdateCheck::HasNewer() || UpdateCheck::IsLatestSkipped())
		return;

	m_updateAnnounced = true;
	OpenUpdateNotifier();
}

void WindowManager::AnnouncePatch()
{
	std::string patch;

	if (GamePatches::TakeAnnouncement(patch))
		NotificationBar::Add("%s", patch.c_str());
}

static void HandleSaveStateHotkeys()
{
	static_assert(Hotkeys::kSaveSlotCount == TrainingSaveStates::kSlotCount,
		"Hotkeys::kSaveSlotCount must match TrainingSaveStates::kSlotCount");

	if (Standby::IsOn() || !SaveStateSlots::IsAvailable())
		return;

	if (Hotkeys::Pressed(Hotkeys::Action_SaveState))
	{
		const int slot = SaveStateSlots::SelectedSlot();
		if (SaveStateSlots::SaveSlot(slot))
			NotificationBar::Add("Save state: saved to Slot %d", slot + 1);
	}

	if (Hotkeys::Pressed(Hotkeys::Action_LoadState))
	{
		const int slot = SaveStateSlots::SelectedSlot();
		if (SaveStateSlots::LoadSlot(slot))
			NotificationBar::Add("Save state: loaded Slot %d", slot + 1);
		else
			NotificationBar::Add("Save state: Slot %d is empty", slot + 1);
	}

	if (Hotkeys::Pressed(Hotkeys::Action_NextSaveSlot))
	{
		const int next = (SaveStateSlots::SelectedSlot() + 1) % TrainingSaveStates::kSlotCount;
		SaveStateSlots::SelectSlot(next);
		NotificationBar::Add("Save state: Slot %d selected (%s)", next + 1,
			SaveStateSlots::HasSlot(next) ? "Saved" : "Empty");
	}

	if (Hotkeys::Pressed(Hotkeys::Action_PrevSaveSlot))
	{
		const int prev = (SaveStateSlots::SelectedSlot() + TrainingSaveStates::kSlotCount - 1)
			% TrainingSaveStates::kSlotCount;
		SaveStateSlots::SelectSlot(prev);
		NotificationBar::Add("Save state: Slot %d selected (%s)", prev + 1,
			SaveStateSlots::HasSlot(prev) ? "Saved" : "Empty");
	}

	for (int slot = 0; slot < TrainingSaveStates::kSlotCount; ++slot)
	{
		if (Hotkeys::SaveSlotActionPressed(Hotkeys::SaveSlotAction_Save, slot))
		{
			if (SaveStateSlots::SaveSlot(slot))
				NotificationBar::Add("Save state: saved to Slot %d", slot + 1);
		}
		else if (Hotkeys::SaveSlotActionPressed(Hotkeys::SaveSlotAction_Load, slot))
		{
			if (SaveStateSlots::LoadSlot(slot))
				NotificationBar::Add("Save state: loaded Slot %d", slot + 1);
			else
				NotificationBar::Add("Save state: Slot %d is empty", slot + 1);
		}
		else if (Hotkeys::SaveSlotActionPressed(Hotkeys::SaveSlotAction_Select, slot))
		{
			SaveStateSlots::SelectSlot(slot);
			NotificationBar::Add("Save state: Slot %d selected (%s)", slot + 1,
				SaveStateSlots::HasSlot(slot) ? "Saved" : "Empty");
		}
	}
}

void WindowManager::HandleHotkeys()
{
	if (m_container == nullptr)
		return;

	RefreshFocus();

	if (IsLoggerOpen() && ButtonIsDown(g_modVals.toggleOverlayKey))
		m_togglePolled = true;

	Hotkeys::Poll();

	if (!Standby::IsOn() && !g_modVals.streamerMode && Features::IsLoaded(FeatureCatalog::Id_Stages))
		StageCamera::OnFrame();
	else if (StageCamera::IsActive())
		StageCamera::SetActive(false);

	if (Hotkeys::Pressed(Hotkeys::Action_ToggleOverlay))
	{
		IWindow* main = m_container->GetWindow(WindowType_Main);
		if (main != nullptr)
		{
			bool allow = true;
			if (g_modVals.streamerMode && !main->IsOpen())
			{
				const DWORD now = GetTickCount();
				if (g_streamerPresses == 0 || now - g_streamerLastPress > kStreamerUnlockMs)
					g_streamerPresses = 1;
				else
					++g_streamerPresses;

				g_streamerLastPress = now;
				allow = g_streamerPresses >= kStreamerUnlockPresses;
				if (allow)
					g_streamerPresses = 0;
			}
			else
			{
				g_streamerPresses = 0;
			}

			if (allow)
			{
				main->Toggle();
				LOG("[Hotkeys] %s toggled the main window %s",
					GetNameFromVirtualKey(g_modVals.toggleOverlayKey),
					main->IsOpen() ? "open" : "closed");
			}
		}
	}

	if (Standby::IsOn() || g_modVals.streamerMode)
		return;

	HandleSaveStateHotkeys();

	if (Hotkeys::Pressed(Hotkeys::Action_FreezeFrame))
		FrameStepper::TogglePaused();

	if (Hotkeys::Repeating(Hotkeys::Action_StepForward,
		static_cast<unsigned>(g_modVals.stepRepeatDelayMs),
		static_cast<unsigned>(g_modVals.stepRepeatIntervalMs)))
		FrameStepper::RequestStep(FrameStepper::GetStepSize());

	if (Hotkeys::Pressed(Hotkeys::Action_ToggleHitbox))
		HitboxOverlay::SetShown(!HitboxOverlay::IsShown());

	if (Hotkeys::Pressed(Hotkeys::Action_ToggleFrameMeter))
		FrameMeterHud::Toggle();

	if (Hotkeys::Pressed(Hotkeys::Action_NextPalette))
		StepPalette(1);

	if (Hotkeys::Pressed(Hotkeys::Action_PreviousPalette))
		StepPalette(-1);

	if (Hotkeys::Pressed(Hotkeys::Action_HideHud))
		BattleCockpit::SetHidden(!BattleCockpit::IsHidden());

	if (Hotkeys::Pressed(Hotkeys::Action_HideFighters) &&
		(!OnlineState::IsOnline() || OnlineTrainingBattle::IsActive()))
		CharacterDraw::Toggle();

	if (Hotkeys::Pressed(Hotkeys::Action_RestartGame))
		RestartFromHotkey();
}


bool WindowManager::GetBackBufferScale(float& outX, float& outY) const
{
	outX = 1.0f;
	outY = 1.0f;

	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();
	if (present.BackBufferWidth == 0 || present.BackBufferHeight == 0 || m_window == nullptr)
		return false;

	RECT client = {};
	if (!GetClientRect(m_window, &client) || client.right <= 0 || client.bottom <= 0)
		return false;

	const bool exclusive = present.Windowed == FALSE;
	RECT monitor = {};

	if (exclusive && !GameMonitorRect(monitor))
		return false;

	outX = PointerRule::BackBufferScale(present.BackBufferWidth, client.right, monitor.right - monitor.left, exclusive);
	outY = PointerRule::BackBufferScale(present.BackBufferHeight, client.bottom, monitor.bottom - monitor.top,
		exclusive);

	return outX != 1.0f || outY != 1.0f;
}

bool WindowManager::GameMonitorRect(RECT& outMonitor) const
{
	const HMONITOR monitor = MonitorFromWindow(m_window, MONITOR_DEFAULTTONEAREST);

	if (monitor == nullptr)
		return false;

	MONITORINFO info = { sizeof(MONITORINFO) };

	if (GetMonitorInfoA(monitor, &info) == 0)
		return false;

	outMonitor = info.rcMonitor;
	return true;
}


LPARAM WindowManager::ScaleMousePosition(LPARAM lParam) const
{
	float scaleX = 1.0f;
	float scaleY = 1.0f;

	if (!GetBackBufferScale(scaleX, scaleY))
		return lParam;

	const int x = static_cast<int>(static_cast<short>(LOWORD(lParam)) * scaleX);
	const int y = static_cast<int>(static_cast<short>(HIWORD(lParam)) * scaleY);

	return MAKELPARAM(static_cast<short>(x), static_cast<short>(y));
}

void WindowManager::ScaleToBackBuffer()
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();

	if (present.BackBufferWidth == 0 || present.BackBufferHeight == 0)
	{
		ApplyScale(g_modVals.uiScale);
		return;
	}

	ImGuiIO& io = ImGui::GetIO();

	io.DisplaySize.x = static_cast<float>(present.BackBufferWidth);
	io.DisplaySize.y = static_cast<float>(present.BackBufferHeight);

	float scaleX = 1.0f;
	float scaleY = 1.0f;

	GetBackBufferScale(scaleX, scaleY);
	FeedOverlayMouse(scaleX, scaleY);
	ApplyScale(g_modVals.uiScale * scaleX);
}

void WindowManager::FeedOverlayMouse(float scaleX, float scaleY)
{
	if (!m_overlayActive)
		return;

	ImVec2 position = { -1.0f, -1.0f };
	const char* const source = OverlayMousePosition(scaleX, scaleY, position);

	ReportOverlayMouse(position, source);

	if (source == nullptr)
		return;

	ImGui::GetIO().AddMousePosEvent(position.x, position.y);

	if (!m_softwareCursor)
		return;

	FeedOverlayButtons();
}

const char* WindowManager::OverlayMousePosition(float scaleX, float scaleY,
	ImVec2& outPosition) const
{
	POINT cursor = {};

	if (GetCursorPos(&cursor) == 0)
		return nullptr;

	POINT client = cursor;
	RECT bounds = {};

	if (m_window != nullptr && GetClientRect(m_window, &bounds) != 0 && bounds.right > 0 &&
		bounds.bottom > 0 && ScreenToClient(m_window, &client) != 0 && client.x >= 0 &&
		client.y >= 0 && client.x < bounds.right && client.y < bounds.bottom)
	{
		outPosition.x = client.x * scaleX;
		outPosition.y = client.y * scaleY;
		return "the window";
	}

	if (!m_softwareCursor || !HotkeyFocus() || !MonitorMousePosition(cursor, outPosition))
		return nullptr;

	const ImGuiIO& io = ImGui::GetIO();

	outPosition.x = ImClamp(outPosition.x, 0.0f, io.DisplaySize.x - 1.0f);
	outPosition.y = ImClamp(outPosition.y, 0.0f, io.DisplaySize.y - 1.0f);

	return "the monitor";
}

bool WindowManager::MonitorMousePosition(POINT cursor, ImVec2& outPosition) const
{
	RECT monitor = {};

	if (!GameMonitorRect(monitor))
		return false;

	const ImGuiIO& io = ImGui::GetIO();

	return PointerRule::MapMonitorPoint(cursor, monitor, io.DisplaySize.x, io.DisplaySize.y, outPosition.x,
		outPosition.y);
}

void WindowManager::FeedOverlayButtons() const
{
	if (!HotkeyFocus())
		return;

	ImGuiIO& io = ImGui::GetIO();

	io.AddMouseButtonEvent(0, ButtonIsDown(m_swappedButtons ? VK_RBUTTON : VK_LBUTTON));
	io.AddMouseButtonEvent(1, ButtonIsDown(m_swappedButtons ? VK_LBUTTON : VK_RBUTTON));
	io.AddMouseButtonEvent(2, ButtonIsDown(VK_MBUTTON));
}

void WindowManager::ReportOverlayMouse(const ImVec2& position, const char* source)
{
	const DWORD now = GetTickCount();

	if (now - m_mouseReportedAt < kMouseReportMs)
		return;

	m_mouseReportedAt = now;

	const ImGuiIO& io = ImGui::GetIO();
	const HWND foreground = GetForegroundWindow();

	RECT client = {};
	POINT cursor = {};

	GetClientRect(m_window, &client);
	GetCursorPos(&cursor);

	LOG_DEBUG("[Overlay mouse] display=%.0fx%.0f client=%ldx%ld screen=%ld,%ld fed=%.0f,%.0f from=%s "
		"window=0x%p foreground=0x%p(%s) software=%d capture=%d",
		io.DisplaySize.x, io.DisplaySize.y, client.right, client.bottom, cursor.x, cursor.y,
		position.x, position.y, source != nullptr ? source : "nothing",
		static_cast<void*>(m_window), static_cast<void*>(foreground),
		foreground == m_window ? "ours" : "another window", m_softwareCursor ? 1 : 0,
		io.WantCaptureMouse ? 1 : 0);
}

void WindowManager::ApplyScale(float scale)
{
	if (scale <= 0.0f || (scale == m_appliedScale && g_modVals.fontSize == m_appliedFontSize))
		return;

	m_appliedFontSize = g_modVals.fontSize;

	ImGuiStyle& style = ImGui::GetStyle();

	const float text = g_modVals.fontSize / kReferenceFontSize;

	style = m_baseStyle;
	style.ScaleAllSizes(scale * text);
	style.FontScaleMain = m_fontScale * scale;
	style.FontSizeBase = g_modVals.fontSize;

	m_appliedScale = scale;
}

namespace {

bool WantsSoftwareCursor()
{
	const auto mode = static_cast<PointerRule::OverlayPointer>(g_modVals.overlayCursor);
	const bool exclusive = DeviceHooks::GetPresentParameters().Windowed == FALSE;

	return PointerRule::DrawsModPointer(mode, exclusive, GraphicsWrapper::IsPresent(), WindowsPointer::IsKept());
}

}

void WindowManager::PollHotkeys()
{
	if (m_hotkeysPolled)
		return;

	m_hotkeysPolled = true;
	PadInput::OnFrame();

	if (m_initialized)
		HandleHotkeys();
}

void WindowManager::Render()
{
	PollHotkeys();
	m_hotkeysPolled = false;

	if (!m_initialized)
	{
		KeyboardCapture::ReleaseAll();
		return;
	}

	RestoreDeviceObjects();

	if (!m_deviceObjectsValid || IsIconic(m_window))
	{
		KeyboardCapture::ReleaseAll();
		return;
	}

	AnnounceUpdate();
	AnnouncePatch();

	const bool streamer = g_modVals.streamerMode;

	m_overlayActive = (m_container != nullptr && m_container->AnyWindowOpen()) ||
		(!streamer && (AddonManager::AnyOverlayOpen() || RmlHost::WantsInput()));

	if (!m_overlayActive)
		KeyboardCapture::ReleaseAll();

	if (!streamer && AddonManager::HasD3D9Renderers() && SUCCEEDED(m_device->BeginScene()))
	{
		AddonManager::OnD3D9Render();
		m_device->EndScene();
	}

	if (!streamer)
		RmlHost::OnRender(m_device);

	const bool notifying = NotificationBar::HasPending();
	const bool subtitling = !streamer && SubtitleHud::IsShowing();
	const bool toasting = Toast::IsShowing();

	if (!m_overlayActive && !notifying && !subtitling && !toasting)
		return;


	m_softwareCursor = WantsSoftwareCursor();
	ImGui::GetIO().MouseDrawCursor = m_softwareCursor;

	ImGui_ImplDX9_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ScaleToBackBuffer();
	ImGui::NewFrame();

	KeyboardCapture::DecayKeyCapture();
	DropRouter::Dispatch();

	if (m_container != nullptr)
		m_container->UpdateAll();

	AddonManager::OnOverlay();
	NotificationBar::Draw();
	if (!streamer)
		SubtitleHud::Draw();
	Toast::Draw();

	ImGui::EndFrame();

	KeyboardCapture::SetTextInputActive(m_overlayActive && (WantsTextInputThisFrame() || RmlHost::WantsTextInput()));

	ImGui::Render();

	if (Overlay12::IsRecording())
	{
		Overlay12::RecordImGui(ImGui::GetDrawData());
	}
	else if (SUCCEEDED(m_device->BeginScene()))
	{
		bool hasNativeTex = false;
		for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
		{
			if (tex != nullptr && tex->TexID != ImTextureID_Invalid &&
				Overlay12::IsNativeTexture(static_cast<uint64_t>(tex->TexID)))
			{
				hasNativeTex = true;
				break;
			}
		}

		if (hasNativeTex)
		{
			Overlay12::InvalidateImGuiTextures();
			RmlHost::OnDeviceLost();
		}
		else
		{
			ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
		}
		m_device->EndScene();
	}

	TextureGraveyard::AfterRender();
}

void WindowManager::OnDeviceLost()
{
	if (!m_initialized)
		return;

	StageCamera::SetActive(false);

	RmlHost::OnDeviceLost();
	Overlay12::InvalidateImGuiTextures();
	ImGui_ImplDX9_InvalidateDeviceObjects();
	m_deviceObjectsValid = false;
}

void WindowManager::OnDeviceReset()
{
	if (!m_initialized)
		return;

	StageCamera::SetActive(false);

	if (ImGui_ImplDX9_CreateDeviceObjects())
	{
		m_deviceObjectsValid = true;
	}
	else
	{
		LOG("ImGui_ImplDX9_CreateDeviceObjects failed after reset");
	}
}
