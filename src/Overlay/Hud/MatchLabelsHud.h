#pragma once

#include <d3d9.h>

namespace MatchLabelsHud
{
	bool Install();
	void Render(IDirect3DDevice9* device);

	float PanelTop(float usual);
}
