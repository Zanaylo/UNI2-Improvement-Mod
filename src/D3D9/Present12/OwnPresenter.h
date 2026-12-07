#pragma once

#include <Windows.h>
#include <d3d9.h>

#include <string>

namespace OwnPresenter
{
	void PrepareParameters(D3DPRESENT_PARAMETERS& parameters);
	bool Present(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& parameters, HWND window);
	void OnDeviceLost();

	const char* StatusText();
	std::string StatsText();
}
