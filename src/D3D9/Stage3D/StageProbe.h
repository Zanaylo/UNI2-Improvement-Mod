#pragma once

#include <d3d9.h>

#include <string>

namespace StageProbe
{
	bool Start();
	void Stop();
	bool IsActive();
	std::string Report();

	void OnFrame();
	void OnDraw(IDirect3DDevice9* device, UINT primitives, const void* caller);
}
