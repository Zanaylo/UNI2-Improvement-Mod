#pragma once

#include <Windows.h>

struct ID3D12CommandQueue;
struct ID3D12Device;
struct ID3D12Resource;
struct IDXGISwapChain;
struct IUnknown;

namespace Device11
{
	struct Runtime
	{
		HMODULE d3d11;
		HMODULE dxgi;
	};

	HRESULT CreateDevice(const Runtime& runtime, bool debug, ID3D12Device** device);
	IUnknown* PresentingDevice(ID3D12Device* device);
	HRESULT WrapSwapBuffer(ID3D12Device* device, IDXGISwapChain* swapChain, ID3D12Resource** buffer);
	void ReleaseSwapBuffers(ID3D12Device* device);
}
