#pragma once

#include <d3d9.h>

namespace FrameListView
{
	void SetVisible(bool visible);
	bool IsVisible();

	void Render(IDirect3DDevice9* device);
}
