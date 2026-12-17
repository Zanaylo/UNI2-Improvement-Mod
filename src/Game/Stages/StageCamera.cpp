#include "Game/Stages/StageCamera.h"

#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Config/keycodes.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/utils.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Stages/StagePlacement.h"
#include "Overlay/Framework/WindowManager.h"
#include "Overlay/Hud/NotificationBar.h"

#include <Windows.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>

namespace {

constexpr const char* kSection = "StageCamera";
constexpr float kMaxDt = 0.05f;
constexpr float kFastMultiplier = 4.0f;
constexpr float kSlowMultiplier = 0.2f;
constexpr float kDegToRad = 0.0174532925f;

constexpr float kMovePerSec = 12.0f;
constexpr float kHorizonPerSec = 0.25f;
constexpr float kMouseDegPerPx = 0.18f;
constexpr float kFovPerNotch = 2.5f;

constexpr float kMostMove = 100000.0f;
constexpr float kMostHorizon = 2.0f;
constexpr float kMostTilt = 89.0f;

bool g_loaded = false;
bool g_active = false;
bool g_cursorLocked = false;
bool g_invertY = false;
int g_pendingActive = -1;
int g_toggleKey = 0;
float g_speed = 1.0f;
float g_sensitivity = 1.0f;
ULONGLONG g_lastTick = 0;
std::atomic<int> g_wheelDelta{ 0 };

bool g_prevToggle = false;
bool g_prevEsc = false;
bool g_prevReset = false;
bool g_prevOverlay = false;

void Load()
{
	g_loaded = true;
	const std::string path = Settings::GetIniPath();

	char buf[64] = {};
	if (Ini::GetString(kSection, "Toggle", "", buf, sizeof(buf), path.c_str()) > 0)
		g_toggleKey = GetVirtualKeyFromName(buf);

	if (Ini::GetString(kSection, "Speed", "1.0", buf, sizeof(buf), path.c_str()) > 0)
		g_speed = std::clamp(static_cast<float>(atof(buf)), StageCamera::kMinSpeed, StageCamera::kMaxSpeed);

	if (Ini::GetString(kSection, "Sensitivity", "1.0", buf, sizeof(buf), path.c_str()) > 0)
	{
		g_sensitivity = std::clamp(static_cast<float>(atof(buf)),
			StageCamera::kMinSensitivity, StageCamera::kMaxSensitivity);
	}

	g_invertY = Ini::GetInt(kSection, "InvertY", 0, path.c_str()) != 0;
}

bool KeyDown(int virtualKey)
{
	return virtualKey != 0 && (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

bool KeyEdge(int virtualKey, bool& previous)
{
	const bool down = KeyDown(virtualKey);
	const bool edge = down && !previous;
	previous = down;
	return edge;
}

void ClearImGuiInput()
{
	if (ImGui::GetCurrentContext() == nullptr)
		return;

	ImGui::ClearActiveID();
	ImGui::SetWindowFocus(nullptr);
	ImGuiIO& io = ImGui::GetIO();
	io.ClearInputKeys();
	io.ClearInputMouse();
}

bool ClientCenter(HWND window, POINT& outCenter, RECT& outClip)
{
	RECT client = {};
	if (window == nullptr || !GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0)
		return false;

	POINT topLeft = { client.left, client.top };
	POINT bottomRight = { client.right, client.bottom };
	if (!ClientToScreen(window, &topLeft) || !ClientToScreen(window, &bottomRight))
		return false;

	outClip = { topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };
	outCenter = { (topLeft.x + bottomRight.x) / 2, (topLeft.y + bottomRight.y) / 2 };
	return true;
}

void ReleaseCursor()
{
	ClipCursor(nullptr);
	ReleaseCapture();
	SetCursor(LoadCursor(nullptr, IDC_ARROW));
	g_cursorLocked = false;
}

float StepDeltaSeconds()
{
	const ULONGLONG now = GetTickCount64();
	if (g_lastTick == 0)
	{
		g_lastTick = now;
		return 0.0f;
	}

	const float dt = static_cast<float>(now - g_lastTick) * 0.001f;
	g_lastTick = now;
	return std::clamp(dt, 0.0f, kMaxDt);
}

bool OverlayIsOpen()
{
	WindowContainer* const container = WindowManager::GetInstance().GetContainer();
	return container != nullptr && container->AnyInteractiveWindowOpen();
}

}

void StageCamera::AddWheel(int delta)
{
	g_wheelDelta.fetch_add(delta, std::memory_order_relaxed);
}

bool StageCamera::IsActive()
{
	return g_active;
}

bool StageCamera::CanActivate()
{
	return !OnlineState::IsOnline() && GameState::IsInMatch() && StagePlacement::Current() >= 0;
}

void StageCamera::RequestActive(bool active)
{
	g_pendingActive = active ? 1 : 0;
}

void StageCamera::SetActive(bool active)
{
	if (!g_loaded)
		Load();

	g_pendingActive = -1;

	if (active == g_active)
		return;

	if (!active)
	{
		g_active = false;
		g_lastTick = 0;
		g_wheelDelta.store(0, std::memory_order_relaxed);
		KeyboardCapture::SetCameraMode(false);
		ReleaseCursor();
		ClearImGuiInput();
		return;
	}

	if (!CanActivate())
		return;

	WindowContainer* const container = WindowManager::GetInstance().GetContainer();
	if (container != nullptr)
		container->CloseInteractive();

	ClearImGuiInput();
	ReleaseCapture();

	g_active = true;
	g_lastTick = 0;
	g_wheelDelta.store(0, std::memory_order_relaxed);
	g_cursorLocked = false;
	g_prevEsc = KeyDown(VK_ESCAPE);
	g_prevReset = KeyDown('R');
	g_prevToggle = KeyDown(g_toggleKey);
	g_prevOverlay = KeyDown(g_modVals.toggleOverlayKey);
	KeyboardCapture::SetCameraMode(true);
	SetCursor(nullptr);

	NotificationBar::Add("Camera mode: WASD move, Q/E down/up, Mouse look, Wheel FOV, R reset, Esc exit");
}

void StageCamera::ResetCurrent()
{
	const int stage = StagePlacement::Current();
	if (stage < 0)
		return;

	StagePlacement::Forget(stage);
	NotificationBar::Add("Camera position reset");
}

void StageCamera::OnFrame()
{
	if (!g_loaded)
		Load();

	if (g_pendingActive == 0)
	{
		SetActive(false);
	}
	else if (g_pendingActive == 1 && !KeyDown(VK_LBUTTON))
	{
		SetActive(true);
	}

	const bool focused = HotkeyFocus();
	const bool toggleEdge = focused && KeyEdge(g_toggleKey, g_prevToggle);

	if (!g_active)
	{
		g_prevEsc = KeyDown(VK_ESCAPE);
		g_prevReset = KeyDown('R');
		g_prevOverlay = KeyDown(g_modVals.toggleOverlayKey);
		if (toggleEdge && !KeyboardCapture::HoldsKeyboard() && CanActivate())
			SetActive(true);
		return;
	}

	const bool escEdge = KeyEdge(VK_ESCAPE, g_prevEsc);
	const bool overlayEdge = KeyEdge(g_modVals.toggleOverlayKey, g_prevOverlay);
	const bool resetEdge = KeyEdge('R', g_prevReset);

	if (toggleEdge || escEdge || overlayEdge || !CanActivate() || !focused || OverlayIsOpen())
	{
		SetActive(false);
		if (overlayEdge && !g_modVals.streamerMode)
		{
			WindowContainer* const container = WindowManager::GetInstance().GetContainer();
			IWindow* const main = container != nullptr ? container->GetWindow(WindowType_Main) : nullptr;
			if (main != nullptr)
				main->Open();
		}
		return;
	}

	const int stage = StagePlacement::Current();
	if (resetEdge)
	{
		ResetCurrent();
		g_wheelDelta.store(0, std::memory_order_relaxed);
		return;
	}

	const HWND window = WindowManager::GetInstance().GetWindow();
	POINT center = {};
	RECT clip = {};
	int mouseDx = 0;
	int mouseDy = 0;

	if (ClientCenter(window, center, clip))
	{
		ClipCursor(&clip);
		POINT cursor = {};
		if (g_cursorLocked && GetCursorPos(&cursor))
		{
			mouseDx = cursor.x - center.x;
			mouseDy = cursor.y - center.y;
		}
		if (!g_cursorLocked || mouseDx != 0 || mouseDy != 0)
			SetCursorPos(center.x, center.y);
		g_cursorLocked = true;
	}

	const float dt = StepDeltaSeconds();
	const int wheel = g_wheelDelta.exchange(0, std::memory_order_relaxed);

	const float forward = (KeyDown('W') ? 1.0f : 0.0f) - (KeyDown('S') ? 1.0f : 0.0f);
	const float strafe = (KeyDown('D') ? 1.0f : 0.0f) - (KeyDown('A') ? 1.0f : 0.0f);
	const float up = ((KeyDown('E') || KeyDown(VK_SPACE)) ? 1.0f : 0.0f) -
		((KeyDown('Q') || KeyDown('C')) ? 1.0f : 0.0f);
	const float horizon = (KeyDown('T') ? 1.0f : 0.0f) - (KeyDown('G') ? 1.0f : 0.0f);

	if (mouseDx == 0 && mouseDy == 0 && wheel == 0 &&
		forward == 0.0f && strafe == 0.0f && up == 0.0f && horizon == 0.0f)
	{
		return;
	}

	StagePlacement::Place place = {};
	if (!StagePlacement::Of(stage, place))
		return;

	if (mouseDx != 0 || mouseDy != 0)
	{
		place.turn -= static_cast<float>(mouseDx) * kMouseDegPerPx * g_sensitivity;
		while (place.turn > 180.0f)
			place.turn -= 360.0f;
		while (place.turn < -180.0f)
			place.turn += 360.0f;

		const float pitchSign = g_invertY ? -1.0f : 1.0f;
		place.tilt = std::clamp(place.tilt + pitchSign * static_cast<float>(mouseDy) * kMouseDegPerPx * g_sensitivity,
			-kMostTilt, kMostTilt);
	}

	if (wheel != 0)
	{
		const float notches = static_cast<float>(wheel) / static_cast<float>(WHEEL_DELTA);
		place.fov = std::clamp(place.fov - notches * kFovPerNotch, StagePlacement::kLeastFov, StagePlacement::kMostFov);
	}

	if (dt > 0.0f && (forward != 0.0f || strafe != 0.0f || up != 0.0f || horizon != 0.0f))
	{
		float mult = g_speed;
		if (KeyDown(VK_SHIFT))
			mult *= kFastMultiplier;
		if (KeyDown(VK_CONTROL))
			mult *= kSlowMultiplier;

		const float step = dt * mult;
		const float yaw = place.turn * kDegToRad;
		const float pitch = place.tilt * kDegToRad;
		const float cosY = std::cos(yaw);
		const float sinY = std::sin(yaw);
		const float cosP = std::cos(pitch);
		const float sinP = std::sin(pitch);

		const float t1x = strafe * cosY - forward * sinY;
		const float t1z = strafe * sinY + forward * cosY;
		const float dPx = t1x;
		const float dPy = t1z * sinP;
		const float dPz = t1z * cosP;

		place.position[0] = std::clamp(place.position[0] + dPx * kMovePerSec * step, -kMostMove, kMostMove);
		place.position[1] = std::clamp(place.position[1] + (dPy - up) * kMovePerSec * step, -kMostMove, kMostMove);
		place.position[2] = std::clamp(place.position[2] + dPz * kMovePerSec * step, -kMostMove, kMostMove);
		place.horizon = std::clamp(place.horizon + horizon * kHorizonPerSec * step, -kMostHorizon, kMostHorizon);
	}

	StagePlacement::Set(stage, place);
}

int StageCamera::ToggleKey()
{
	if (!g_loaded)
		Load();

	return g_toggleKey;
}

void StageCamera::SetToggleKey(int virtualKey)
{
	if (!g_loaded)
		Load();

	g_toggleKey = virtualKey;
	Settings::SaveString(kSection, "Toggle", virtualKey != 0 ? GetNameFromVirtualKey(virtualKey) : "");
}

float StageCamera::Speed()
{
	if (!g_loaded)
		Load();

	return g_speed;
}

void StageCamera::SetSpeed(float speed)
{
	if (!g_loaded)
		Load();

	g_speed = std::clamp(speed, kMinSpeed, kMaxSpeed);
}

void StageCamera::SaveSpeed()
{
	if (!g_loaded)
		Load();

	Settings::SaveFloat(kSection, "Speed", g_speed);
}

float StageCamera::Sensitivity()
{
	if (!g_loaded)
		Load();

	return g_sensitivity;
}

void StageCamera::SetSensitivity(float sensitivity)
{
	if (!g_loaded)
		Load();

	g_sensitivity = std::clamp(sensitivity, kMinSensitivity, kMaxSensitivity);
}

void StageCamera::SaveSensitivity()
{
	if (!g_loaded)
		Load();

	Settings::SaveFloat(kSection, "Sensitivity", g_sensitivity);
}

bool StageCamera::InvertY()
{
	if (!g_loaded)
		Load();

	return g_invertY;
}

void StageCamera::SetInvertY(bool invert)
{
	if (!g_loaded)
		Load();

	g_invertY = invert;
	Settings::SaveInt(kSection, "InvertY", invert ? 1 : 0);
}
