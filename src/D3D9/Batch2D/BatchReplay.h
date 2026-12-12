#pragma once

#include "D3D9/Batch2D/ReplayRule.h"

#include <d3d9.h>

#include <string>

namespace BatchReplay
{
	bool Start(int first, int count, Batch2D::ReplayScope scope);
	void Stop();
	bool IsActive();
	std::string Report();
	void OnDraw(IDirect3DDevice9* device);

	void OnFrame();
}
