#include "D3D9/Device12/WindowPlacement.h"

#include "Core/Harness/Harness.h"
#include "Core/logger.h"

namespace {

constexpr DWORD kWindowedFrameMask = WS_OVERLAPPEDWINDOW | WS_BORDER | WS_DLGFRAME;
constexpr DWORD kFullscreenStyleAdd = WS_POPUP | WS_VISIBLE;
constexpr DWORD kWindowedExFrameMask = WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE;
constexpr int kFallbackWidth = 1280;
constexpr int kFallbackHeight = 720;

int RectWidth(const RECT& rect)
{
	return static_cast<int>(rect.right - rect.left);
}

int RectHeight(const RECT& rect)
{
	return static_cast<int>(rect.bottom - rect.top);
}

bool SameRect(const RECT& a, int x, int y, int width, int height)
{
	return a.left == x && a.top == y && RectWidth(a) == width && RectHeight(a) == height;
}

}

namespace Device12 {

WindowPlacement::Action WindowPlacement::Decide(const Request& request)
{
	Action action = {};

	if (!request.windowed)
	{
		const DWORD wantedStyle = (request.style & ~kWindowedFrameMask) | kFullscreenStyleAdd;
		const DWORD wantedExStyle = request.exStyle & ~kWindowedExFrameMask;

		action.applyStyle = wantedStyle != request.style;
		action.style = wantedStyle;
		action.applyExStyle = wantedExStyle != request.exStyle;
		action.exStyle = wantedExStyle;

		const bool hasMonitor = RectWidth(request.monitorRect) > 0 && RectHeight(request.monitorRect) > 0;
		const int targetX = hasMonitor ? static_cast<int>(request.monitorRect.left) : 0;
		const int targetY = hasMonitor ? static_cast<int>(request.monitorRect.top) : 0;
		const int targetW = hasMonitor ? RectWidth(request.monitorRect)
			: (request.backBufferWidth > 0 ? static_cast<int>(request.backBufferWidth) : kFallbackWidth);
		const int targetH = hasMonitor ? RectHeight(request.monitorRect)
			: (request.backBufferHeight > 0 ? static_cast<int>(request.backBufferHeight) : kFallbackHeight);

		if (!SameRect(request.windowRect, targetX, targetY, targetW, targetH) ||
			RectWidth(request.clientRect) <= 0 || RectHeight(request.clientRect) <= 0)
		{
			action.moveOrSize = true;
			action.keepPosition = false;
			action.x = targetX;
			action.y = targetY;
			action.width = targetW;
			action.height = targetH;
		}

		action.show = (!request.visible || request.iconic) && !request.quietHarness;
		return action;
	}

	const bool emptyClient = RectWidth(request.clientRect) <= 0 || RectHeight(request.clientRect) <= 0;
	if (emptyClient)
	{
		action.moveOrSize = true;
		action.keepPosition = true;
		action.width = request.backBufferWidth > 0 ? static_cast<int>(request.backBufferWidth) : kFallbackWidth;
		action.height = request.backBufferHeight > 0 ? static_cast<int>(request.backBufferHeight) : kFallbackHeight;
	}

	action.show = (!request.visible && !request.quietHarness) || (emptyClient && !request.quietHarness);
	return action;
}

void WindowPlacement::Apply(HWND window, const D3DPRESENT_PARAMETERS& params)
{
	if (window == nullptr || !IsWindow(window))
		return;

	const DWORD style = static_cast<DWORD>(GetWindowLongA(window, GWL_STYLE));
	if ((style & WS_CHILD) != 0)
		return;

	Request request = {};
	request.windowed = params.Windowed != FALSE;
	request.backBufferWidth = params.BackBufferWidth;
	request.backBufferHeight = params.BackBufferHeight;
	request.style = style;
	request.exStyle = static_cast<DWORD>(GetWindowLongA(window, GWL_EXSTYLE));
	request.visible = IsWindowVisible(window) != FALSE;
	request.iconic = IsIconic(window) != FALSE;
	request.quietHarness = Harness::IsActive();

	GetWindowRect(window, &request.windowRect);
	GetClientRect(window, &request.clientRect);

	MONITORINFO monitorInfo = {};
	monitorInfo.cbSize = sizeof(monitorInfo);
	const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
	if (monitor != nullptr && GetMonitorInfoA(monitor, &monitorInfo))
		request.monitorRect = monitorInfo.rcMonitor;

	const Action action = Decide(request);
	if (!action.applyStyle && !action.applyExStyle && !action.moveOrSize && !action.show)
		return;

	if (action.applyStyle)
		SetWindowLongA(window, GWL_STYLE, static_cast<LONG>(action.style));

	if (action.applyExStyle)
		SetWindowLongA(window, GWL_EXSTYLE, static_cast<LONG>(action.exStyle));

	int posX = action.x;
	int posY = action.y;
	int width = action.width;
	int height = action.height;

	if (action.moveOrSize && request.windowed)
	{
		RECT adjusted = { 0, 0, width, height };
		const DWORD activeStyle = action.applyStyle ? action.style : request.style;
		const DWORD activeExStyle = action.applyExStyle ? action.exStyle : request.exStyle;
		if (AdjustWindowRectEx(&adjusted, activeStyle, FALSE, activeExStyle))
		{
			width = RectWidth(adjusted);
			height = RectHeight(adjusted);
		}
	}

	UINT flags = SWP_FRAMECHANGED;
	if (!action.moveOrSize)
		flags |= SWP_NOMOVE | SWP_NOSIZE;
	else if (action.keepPosition)
		flags |= SWP_NOMOVE;

	if (request.quietHarness)
		flags |= SWP_NOACTIVATE | SWP_NOZORDER;
	else if (action.show || !request.windowed)
		flags |= SWP_SHOWWINDOW;

	const HWND insertAfter = (request.quietHarness || request.windowed) ? nullptr : HWND_TOP;
	if (insertAfter == nullptr)
		flags |= SWP_NOZORDER;

	SetWindowPos(window, insertAfter, posX, posY, width, height, flags);

	if (action.show)
		ShowWindow(window, SW_SHOW);

	UpdateWindow(window);

	RECT afterRect = {};
	RECT afterClient = {};
	GetWindowRect(window, &afterRect);
	GetClientRect(window, &afterClient);

	LOG("[WindowPlacement] %s window 0x%p: %ldx%ld (client %ldx%ld) -> %ld,%ld %ldx%ld (client %ldx%ld)",
		request.windowed ? "windowed" : "fullscreen", static_cast<void*>(window),
		request.windowRect.right - request.windowRect.left, request.windowRect.bottom - request.windowRect.top,
		request.clientRect.right - request.clientRect.left, request.clientRect.bottom - request.clientRect.top,
		afterRect.left, afterRect.top, afterRect.right - afterRect.left, afterRect.bottom - afterRect.top,
		afterClient.right - afterClient.left, afterClient.bottom - afterClient.top);
}

}
