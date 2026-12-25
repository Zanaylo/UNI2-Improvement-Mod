#pragma once

#include "Core/ComRef.h"
#include "D3D9/Device11/Child.h"

#include <d3d11_4.h>

#include <vector>

struct __declspec(uuid("5b9c0d4e-7a51-4f0c-9d0b-3c1f2e8a6d17")) IDirectRootSignatures : public IUnknown
{
	virtual HRESULT STDMETHODCALLTYPE CreateRootSignatureFrom(const D3D12_ROOT_SIGNATURE_DESC& desc, REFIID id, void** out) = 0;
};

namespace Device11
{
	struct TableRange
	{
		D3D12_DESCRIPTOR_RANGE_TYPE type;
		UINT count;
		UINT shaderRegister;
		UINT offset;
	};

	struct RootParameter
	{
		D3D12_ROOT_PARAMETER_TYPE type;
		UINT shaderRegister;
		bool vertex;
		bool pixel;
		std::vector<TableRange> ranges;
	};

	struct FixedSampler
	{
		UINT shaderRegister;
		ComRef<ID3D11SamplerState> state;
	};

	class RootSignature final : public Child<ID3D12RootSignature>
	{
	public:
		static constexpr UINT kMostParameters = 8;

		explicit RootSignature(ID3D12Device* device) : Child(device) {}

		HRESULT Create(ID3D11Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc);
		const std::vector<RootParameter>& Parameters() const { return m_parameters; }
		const std::vector<FixedSampler>& Samplers() const { return m_samplers; }

	private:
		std::vector<RootParameter> m_parameters;
		std::vector<FixedSampler> m_samplers;
	};
}
