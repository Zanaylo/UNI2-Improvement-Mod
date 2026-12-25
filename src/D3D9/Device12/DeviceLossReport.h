#pragma once

#include <Windows.h>

struct ID3D12Device;

namespace DeviceLossReport
{
	void EnableTrace(HMODULE d3d12);
	void LogAdapter(ID3D12Device* device, HMODULE dxgi);
	void Check(ID3D12Device* device, HMODULE dxgi, const char* where, HRESULT result);
}
