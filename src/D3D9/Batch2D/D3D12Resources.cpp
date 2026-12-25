#include "D3D9/Batch2D/D3D12Resources.h"

#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device11/RootSignature.h"

namespace Batch2D {

namespace {

using SerializeRootSignatureFn = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**,
	ID3DBlob**);

}

D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes)
{
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = bytes;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	return desc;
}

HRESULT CreateBuffer(ID3D12Device* device, D3D12_HEAP_TYPE heap, UINT64 bytes, D3D12_RESOURCE_STATES state,
	ComRef<ID3D12Resource>& buffer)
{
	const D3D12_HEAP_PROPERTIES properties = { heap };
	const D3D12_RESOURCE_DESC desc = BufferDesc(bytes);
	buffer.Reset();
	return device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, __uuidof(ID3D12Resource),
		buffer.OutVoid());
}

HRESULT CreateTexture(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state,
	ComRef<ID3D12Resource>& texture)
{
	const D3D12_HEAP_PROPERTIES properties = { D3D12_HEAP_TYPE_DEFAULT };
	texture.Reset();
	return device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, __uuidof(ID3D12Resource),
		texture.OutVoid());
}

HRESULT CreateRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc, ComRef<ID3D12RootSignature>& signature)
{
	ComRef<IDirectRootSignatures> direct;
	if (SUCCEEDED(device->QueryInterface(__uuidof(IDirectRootSignatures), direct.OutVoid())))
		return direct->CreateRootSignatureFrom(desc, __uuidof(ID3D12RootSignature), signature.OutVoid());

	const auto serialize = reinterpret_cast<SerializeRootSignatureFn>(
		GetProcAddress(D3D9On12::LoadSystemModule("d3d12.dll"), "D3D12SerializeRootSignature"));
	if (serialize == nullptr)
		return E_NOINTERFACE;

	ComRef<ID3DBlob> blob;
	ComRef<ID3DBlob> errors;
	const HRESULT result = serialize(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.Out(), errors.Out());
	if (FAILED(result))
		return result;

	return device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
		signature.OutVoid());
}

}
