#pragma once

#include "D3D9/Device/RendererChoice.h"

#include <Windows.h>

struct IDirect3D9;
struct IDirect3DDevice9;
struct ID3D12Device;
struct ID3D12CommandQueue;

namespace D3D9On12
{
	bool IsEnabled();
	IDirect3D9* Create(UINT sdkVersion);
	void OnDeviceCreated(IDirect3DDevice9* device);

	HMODULE LoadSystemModule(const char* name);

	bool IsRunning();
	bool IsNative();
	bool PresentsItself();
	RendererChoice::Renderer Chosen();
	void Choose(RendererChoice::Renderer renderer);
	void LogDebugMessages();
	const char* StatusText();

	ID3D12Device* Device();
	ID3D12CommandQueue* Queue();
}
