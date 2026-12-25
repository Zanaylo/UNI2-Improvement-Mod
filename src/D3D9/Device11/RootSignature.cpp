#include "D3D9/Device11/RootSignature.h"

#include "D3D9/Device11/StateTranslation.h"

namespace Device11 {

namespace {

std::vector<TableRange> RangesOf(const D3D12_ROOT_DESCRIPTOR_TABLE& table)
{
	std::vector<TableRange> ranges;
	UINT next = 0;
	for (UINT index = 0; index < table.NumDescriptorRanges; ++index)
	{
		const D3D12_DESCRIPTOR_RANGE& range = table.pDescriptorRanges[index];
		const UINT offset = range.OffsetInDescriptorsFromTableStart == D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND
			? next : range.OffsetInDescriptorsFromTableStart;
		ranges.push_back({ range.RangeType, range.NumDescriptors, range.BaseShaderRegister, offset });
		next = offset + range.NumDescriptors;
	}

	return ranges;
}

bool IsSupported(const D3D12_ROOT_PARAMETER& parameter)
{
	return parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS ||
		parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_CBV ||
		parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
}

UINT RegisterOf(const D3D12_ROOT_PARAMETER& parameter)
{
	if (parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS)
		return parameter.Constants.ShaderRegister;

	return parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_CBV ? parameter.Descriptor.ShaderRegister : 0;
}

}

HRESULT RootSignature::Create(ID3D11Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc)
{
	if (desc.NumParameters > kMostParameters)
		return Unsupported("a root signature with this many parameters");

	for (UINT index = 0; index < desc.NumParameters; ++index)
	{
		const D3D12_ROOT_PARAMETER& parameter = desc.pParameters[index];
		if (!IsSupported(parameter))
			return Unsupported("a root SRV or UAV");

		RootParameter made = {};
		made.type = parameter.ParameterType;
		made.shaderRegister = RegisterOf(parameter);
		made.vertex = parameter.ShaderVisibility != D3D12_SHADER_VISIBILITY_PIXEL;
		made.pixel = parameter.ShaderVisibility != D3D12_SHADER_VISIBILITY_VERTEX;
		if (parameter.ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)
			made.ranges = RangesOf(parameter.DescriptorTable);

		m_parameters.push_back(std::move(made));
	}

	for (UINT index = 0; index < desc.NumStaticSamplers; ++index)
	{
		const D3D11_SAMPLER_DESC sampler = ToSamplerState(desc.pStaticSamplers[index]);
		FixedSampler made = {};
		made.shaderRegister = desc.pStaticSamplers[index].ShaderRegister;
		const HRESULT result = device->CreateSamplerState(&sampler, made.state.Out());
		if (FAILED(result))
			return result;

		m_samplers.push_back(std::move(made));
	}

	return S_OK;
}

}
