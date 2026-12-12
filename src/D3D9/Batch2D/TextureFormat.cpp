#include "D3D9/Batch2D/TextureFormat.h"

namespace Batch2D {

namespace {

constexpr D3DFORMAT kDxt1 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '1'));
constexpr D3DFORMAT kDxt3 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '3'));
constexpr D3DFORMAT kDxt5 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '5'));

}

DXGI_FORMAT ToTextureFormat(D3DFORMAT format)
{
	switch (format)
	{
	case D3DFMT_A8R8G8B8:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	case D3DFMT_X8R8G8B8:
		return DXGI_FORMAT_B8G8R8X8_UNORM;
	case D3DFMT_A8B8G8R8:
	case D3DFMT_X8B8G8R8:
		return DXGI_FORMAT_R8G8B8A8_UNORM;
	case D3DFMT_A8:
		return DXGI_FORMAT_A8_UNORM;
	case D3DFMT_L8:
		return DXGI_FORMAT_R8_UNORM;
	case D3DFMT_A4R4G4B4:
		return DXGI_FORMAT_B4G4R4A4_UNORM;
	case D3DFMT_R5G6B5:
		return DXGI_FORMAT_B5G6R5_UNORM;
	case D3DFMT_A1R5G5B5:
		return DXGI_FORMAT_B5G5R5A1_UNORM;
	case kDxt1:
		return DXGI_FORMAT_BC1_UNORM;
	case kDxt3:
		return DXGI_FORMAT_BC2_UNORM;
	case kDxt5:
		return DXGI_FORMAT_BC3_UNORM;
	default:
		return DXGI_FORMAT_UNKNOWN;
	}
}

UINT ShaderMappingFor(DXGI_FORMAT format)
{
	if (format == DXGI_FORMAT_R8_UNORM)
		return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5);

	return D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
}

}
