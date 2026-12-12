#include "D3D9/Stage3D/DepthState.h"

namespace Stage3D {

namespace {

constexpr uint32_t kFirstComparison = D3D12_COMPARISON_FUNC_NEVER;
constexpr uint32_t kLastComparison = D3D12_COMPARISON_FUNC_ALWAYS;

D3D12_COMPARISON_FUNC ToComparison(uint32_t function)
{
	if (function < kFirstComparison || function > kLastComparison)
		return D3D12_COMPARISON_FUNC_LESS_EQUAL;

	return static_cast<D3D12_COMPARISON_FUNC>(function);
}

}

D3D12_DEPTH_STENCIL_DESC ToDepthState(uint32_t enable, uint32_t write, uint32_t function)
{
	D3D12_DEPTH_STENCIL_DESC desc = {};
	desc.DepthEnable = enable != 0 ? TRUE : FALSE;
	desc.DepthWriteMask = enable != 0 && write != 0 ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	desc.DepthFunc = ToComparison(function);
	desc.StencilEnable = FALSE;
	return desc;
}

}
