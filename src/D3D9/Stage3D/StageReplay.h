#pragma once

#include "D3D9/Device/StageDetail.h"

#include <d3d9.h>

#include <string>

namespace StageReplay
{
	bool Start(int first, int count);
	void Stop();
	bool IsActive();
	std::string Report();

	void OnFrame();
	void BeforeDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw);
	void AfterDraw(IDirect3DDevice9* device);
}
