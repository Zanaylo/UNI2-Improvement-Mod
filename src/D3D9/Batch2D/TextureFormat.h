#pragma once

#include <d3d12.h>
#include <d3d9.h>
#include <dxgiformat.h>

namespace Batch2D
{
	DXGI_FORMAT ToTextureFormat(D3DFORMAT format);
	UINT ShaderMappingFor(DXGI_FORMAT format);
}
