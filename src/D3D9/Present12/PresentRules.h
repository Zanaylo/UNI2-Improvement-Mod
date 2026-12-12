#pragma once

#include <Windows.h>
#include <d3d9.h>

#include <string>

namespace PresentRules
{
	struct WindowState
	{
		bool minimized = false;
		bool visible = false;
		bool inFront = false;
		RECT frame = {};
		RECT client = {};
	};

	unsigned SyncInterval(DWORD presentationInterval);
	D3DFORMAT BackBufferFormat(D3DFORMAT asked, BOOL windowed);
	D3DFORMAT FormatShownToGame(D3DFORMAT asked, D3DFORMAT used);
	std::string DescribeWindow(const WindowState& state);
}
