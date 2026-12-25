#pragma once

#include "Core/ComRef.h"
#include "D3D9/Device11/Child.h"
#include "D3D9/Device11/ShaderUsage.h"

#include <d3d11_4.h>

namespace Device11
{
	class Pipeline final : public Child<ID3D12PipelineState>
	{
	public:
		explicit Pipeline(ID3D12Device* device) : Child(device) {}

		HRESULT Create(ID3D11Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc);
		HRESULT STDMETHODCALLTYPE GetCachedBlob(ID3DBlob**) override { return Unsupported("ID3D12PipelineState::GetCachedBlob"); }

		void Bind(ID3D11DeviceContext* context, const float blendFactor[4], UINT stencilRef) const;
		const ShaderUsage& VertexUsage() const { return m_vertexUsage; }
		const ShaderUsage& PixelUsage() const { return m_pixelUsage; }

	private:
		HRESULT CreateLayout(ID3D11Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc);

		ShaderUsage m_vertexUsage = {};
		ShaderUsage m_pixelUsage = {};
		UINT m_sampleMask = 0;
		ComRef<ID3D11VertexShader> m_vertex;
		ComRef<ID3D11PixelShader> m_pixel;
		ComRef<ID3D11InputLayout> m_layout;
		ComRef<ID3D11BlendState> m_blend;
		ComRef<ID3D11RasterizerState> m_rasterizer;
		ComRef<ID3D11DepthStencilState> m_depth;
	};
}
