#pragma once

#include <Windows.h>
#include <d3d12.h>

#include <string>

namespace DeviceLossText
{
	const char* Reason(HRESULT result);
	std::string DriverVersion(const LARGE_INTEGER& version);
	const char* Operation(D3D12_AUTO_BREADCRUMB_OP operation);
	std::string StoppedAt(const D3D12_AUTO_BREADCRUMB_OP* history, UINT count, UINT completed);
}
