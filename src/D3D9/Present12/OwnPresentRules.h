#pragma once

#include <Windows.h>
#include <d3d9.h>

namespace OwnPresentRules
{
	unsigned SyncInterval(DWORD presentationInterval);
	D3DFORMAT BackBufferFormat(D3DFORMAT asked, BOOL windowed);
	D3DFORMAT FormatShownToGame(D3DFORMAT asked, D3DFORMAT used);
}
