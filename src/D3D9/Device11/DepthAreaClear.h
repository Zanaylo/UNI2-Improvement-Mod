#pragma once

#include "D3D9/Device11/Context.h"

#include <d3d12.h>

namespace Device11
{
	// ClearDepthStencilView takes no rectangle in Direct3D 11 and ClearView refuses depth, so an area is cleared by drawing on it.
	class DepthAreaClear
	{
	public:
		bool Draw(const Context& context, ID3D11DepthStencilView* target, UINT flags, float depth, UINT8 stencil,
			const D3D12_RECT* areas, UINT count);

	private:
		static constexpr UINT kFlagCombinations = 4;

		bool Prepare(ID3D11Device* device);
		ID3D11DepthStencilState* StateFor(ID3D11Device* device, UINT flags);

		bool m_tried = false;
		ComRef<ID3D11VertexShader> m_shader;
		ComRef<ID3D11RasterizerState> m_rasterizer;
		ComRef<ID3D11DepthStencilState> m_states[kFlagCombinations];
	};
}
