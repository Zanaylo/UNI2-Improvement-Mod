#include "D3D9/Present12/PresentRules.h"

#include <cstdio>

namespace {

constexpr unsigned kNoSync = 0;
constexpr unsigned kEveryRefresh = 1;

}

unsigned PresentRules::SyncInterval(DWORD presentationInterval)
{
	switch (presentationInterval)
	{
	case D3DPRESENT_INTERVAL_IMMEDIATE:
		return kNoSync;
	case D3DPRESENT_INTERVAL_TWO:
		return 2;
	case D3DPRESENT_INTERVAL_THREE:
		return 3;
	case D3DPRESENT_INTERVAL_FOUR:
		return 4;
	default:
		return kEveryRefresh;
	}
}

D3DFORMAT PresentRules::BackBufferFormat(D3DFORMAT asked, BOOL windowed)
{
	if (!windowed)
		return asked;

	if (asked != D3DFMT_UNKNOWN && asked != D3DFMT_X8R8G8B8)
		return asked;

	return D3DFMT_A8R8G8B8;
}

// The game creates its text and menu layers in this format; given the alpha one, they were taken for stage targets,
// scaled and magnified with a linear filter, which blurred text and button art.
D3DFORMAT PresentRules::FormatShownToGame(D3DFORMAT asked, D3DFORMAT used)
{
	const bool alphaAdded = used == D3DFMT_A8R8G8B8 && (asked == D3DFMT_UNKNOWN || asked == D3DFMT_X8R8G8B8);
	return alphaAdded ? D3DFMT_X8R8G8B8 : used;
}

std::string PresentRules::DescribeWindow(const WindowState& state)
{
	char text[192] = {};
	sprintf_s(text, "%s, %s, %s, window at %ld,%ld size %ldx%ld, client %ldx%ld",
		state.minimized ? "minimized" : "not minimized", state.visible ? "visible" : "not visible",
		state.inFront ? "in front" : "behind another window", state.frame.left, state.frame.top,
		state.frame.right - state.frame.left, state.frame.bottom - state.frame.top,
		state.client.right - state.client.left, state.client.bottom - state.client.top);

	return text;
}
