#pragma once

#include "D3D9/Present12/PicturePredictor.h"

#include <Windows.h>
#include <d3d9.h>

#include <string>

namespace OwnPresenter
{
	struct Counts
	{
		long presented;
		long predicted;
		long notPredicted;
	};

	void PrepareParameters(D3DPRESENT_PARAMETERS& parameters);
	void ShowGameItsFormat(D3DPRESENT_PARAMETERS& parameters, D3DFORMAT asked);
	bool Present(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& parameters, HWND window);
	bool PresentNative(ID3D12Resource* picture, uint32_t serial, const D3DPRESENT_PARAMETERS& parameters, HWND window);
	void OnDeviceLost();
	void SetPredictor(IPicturePredictor* predictor, int testRate);
	int RefreshRate();
	bool IsRunning();
	bool WillPresent();
	bool ScreenOutrunsTicks();
	Counts PictureCounts();

	const char* StatusText();
	std::string StatsText();
}
