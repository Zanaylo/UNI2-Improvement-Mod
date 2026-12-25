#include "D3D9/Device11/Driver.h"

#include "D3D9/Device11/Device.h"
#include "D3D9/Device11/Resource.h"

#include <dxgi1_4.h>

namespace Device11 {

namespace {

using CreateFactoryFn = HRESULT(WINAPI*)(UINT, REFIID, void**);
constexpr D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

HRESULT FirstAdapter(HMODULE dxgi, ComRef<IDXGIAdapter>& adapter)
{
	const auto createFactory = reinterpret_cast<CreateFactoryFn>(GetProcAddress(dxgi, "CreateDXGIFactory2"));
	if (createFactory == nullptr)
		return E_NOINTERFACE;

	ComRef<IDXGIFactory2> factory;
	const HRESULT result = createFactory(0, __uuidof(IDXGIFactory2), factory.OutVoid());
	return SUCCEEDED(result) ? factory->EnumAdapters(0, adapter.Out()) : result;
}

Device* Ours(ID3D12Device* device)
{
	return static_cast<Device*>(static_cast<Object<ID3D12Device>*>(device));
}

}

HRESULT CreateDevice(const Runtime& runtime, bool debug, ID3D12Device** device)
{
	const auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(runtime.d3d11, "D3D11CreateDevice"));
	if (create == nullptr)
		return E_NOINTERFACE;

	// Without an adapter of its own DXVK's d3d11.dll asks for "dxgi.dll" by name and gets the system's when that one is already loaded.
	ComRef<IDXGIAdapter> adapter;
	HRESULT result = FirstAdapter(runtime.dxgi, adapter);
	if (FAILED(result))
		return result;

	const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | (debug ? D3D11_CREATE_DEVICE_DEBUG : 0u);
	ComRef<ID3D11Device> base;
	ComRef<ID3D11DeviceContext> immediate;
	result = create(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, kLevels, ARRAYSIZE(kLevels), D3D11_SDK_VERSION, base.Out(),
		nullptr, immediate.Out());
	if (FAILED(result))
		return result;

	Context context;
	if (FAILED(result = base->QueryInterface(__uuidof(ID3D11Device5), context.device.OutVoid())) ||
		FAILED(result = immediate->QueryInterface(__uuidof(ID3D11DeviceContext4), context.immediate.OutVoid())) ||
		FAILED(result = immediate->QueryInterface(__uuidof(ID3D11Multithread), context.lock.OutVoid())))
		return result;

	context.lock->SetMultithreadProtected(TRUE);
	*device = new Device(std::move(context));
	return S_OK;
}

IUnknown* PresentingDevice(ID3D12Device* device)
{
	return Ours(device)->Native().device.Get();
}

HRESULT WrapSwapBuffer(ID3D12Device* device, IDXGISwapChain* swapChain, ID3D12Resource** buffer)
{
	ComRef<ID3D11Texture2D> texture;
	const HRESULT result = swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), texture.OutVoid());
	if (FAILED(result))
		return result;

	return Ours(device)->WrapTexture(texture.Get(), buffer);
}

void ReleaseSwapBuffers(ID3D12Device* device)
{
	Context& context = Ours(device)->Native();
	const ContextLock lock(context);
	context.immediate->ClearState();
	context.immediate->Flush();
}

}
