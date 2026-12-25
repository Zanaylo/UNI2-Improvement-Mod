#include "D3D9/Device11/Pipeline.h"

#include "D3D9/Device11/StateTranslation.h"

#include <vector>

namespace Device11 {

HRESULT Pipeline::Create(ID3D11Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
{
	if (!ReadShaderUsage(desc.VS.pShaderBytecode, desc.VS.BytecodeLength, m_vertexUsage) ||
		!ReadShaderUsage(desc.PS.pShaderBytecode, desc.PS.BytecodeLength, m_pixelUsage))
		return E_INVALIDARG;

	const D3D11_BLEND_DESC blend = ToBlendState(desc.BlendState);
	const D3D11_RASTERIZER_DESC rasterizer = ToRasterizerState(desc.RasterizerState);
	const D3D11_DEPTH_STENCIL_DESC depth = ToDepthStencilState(desc.DepthStencilState);
	m_sampleMask = desc.SampleMask;

	HRESULT result = device->CreateVertexShader(desc.VS.pShaderBytecode, desc.VS.BytecodeLength, nullptr, m_vertex.Out());
	if (SUCCEEDED(result))
		result = device->CreatePixelShader(desc.PS.pShaderBytecode, desc.PS.BytecodeLength, nullptr, m_pixel.Out());
	if (SUCCEEDED(result))
		result = CreateLayout(device, desc);
	if (SUCCEEDED(result))
		result = device->CreateBlendState(&blend, m_blend.Out());
	if (SUCCEEDED(result))
		result = device->CreateRasterizerState(&rasterizer, m_rasterizer.Out());
	if (SUCCEEDED(result))
		result = device->CreateDepthStencilState(&depth, m_depth.Out());

	return result;
}

HRESULT Pipeline::CreateLayout(ID3D11Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
{
	if (desc.InputLayout.NumElements == 0)
		return S_OK;

	std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
	for (UINT index = 0; index < desc.InputLayout.NumElements; ++index)
	{
		const D3D12_INPUT_ELEMENT_DESC& element = desc.InputLayout.pInputElementDescs[index];
		elements.push_back({ element.SemanticName, element.SemanticIndex, element.Format, element.InputSlot,
			element.AlignedByteOffset, static_cast<D3D11_INPUT_CLASSIFICATION>(element.InputSlotClass), element.InstanceDataStepRate });
	}

	return device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), desc.VS.pShaderBytecode,
		desc.VS.BytecodeLength, m_layout.Out());
}

void Pipeline::Bind(ID3D11DeviceContext* context, const float blendFactor[4], UINT stencilRef) const
{
	context->VSSetShader(m_vertex.Get(), nullptr, 0);
	context->PSSetShader(m_pixel.Get(), nullptr, 0);
	context->IASetInputLayout(m_layout.Get());
	context->OMSetBlendState(m_blend.Get(), blendFactor, m_sampleMask);
	context->RSSetState(m_rasterizer.Get());
	context->OMSetDepthStencilState(m_depth.Get(), stencilRef);
}

}
