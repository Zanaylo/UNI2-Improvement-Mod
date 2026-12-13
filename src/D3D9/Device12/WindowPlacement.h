#pragma once

#include <Windows.h>
#include <d3d9.h>

namespace Device12 {
namespace WindowPlacement
{
	struct Request
	{
		bool windowed;
		UINT backBufferWidth;
		UINT backBufferHeight;
		RECT windowRect;
		RECT clientRect;
		RECT monitorRect;
		DWORD style;
		DWORD exStyle;
		bool visible;
		bool iconic;
		bool quietHarness;
	};

	struct Action
	{
		bool applyStyle;
		DWORD style;
		bool applyExStyle;
		DWORD exStyle;
		bool moveOrSize;
		bool keepPosition;
		int x;
		int y;
		int width;
		int height;
		bool show;
	};

	Action Decide(const Request& request);

	void Apply(HWND window, const D3DPRESENT_PARAMETERS& params);
}
}
