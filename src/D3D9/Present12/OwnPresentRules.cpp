#include "D3D9/Present12/OwnPresentRules.h"

namespace {

constexpr unsigned kNoSync = 0;
constexpr unsigned kEveryRefresh = 1;

}

unsigned OwnPresentRules::SyncInterval(DWORD presentationInterval)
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

D3DFORMAT OwnPresentRules::BackBufferFormat(D3DFORMAT asked, BOOL windowed)
{
	if (!windowed)
		return asked;

	if (asked != D3DFMT_UNKNOWN && asked != D3DFMT_X8R8G8B8)
		return asked;

	return D3DFMT_A8R8G8B8;
}
