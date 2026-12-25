#include "D3D9/Device12/DeviceLossText.h"

#include <cstdio>

namespace {

constexpr UINT kOperationsBefore = 4;

}

const char* DeviceLossText::Reason(HRESULT result)
{
	switch (result)
	{
	case DXGI_ERROR_DEVICE_HUNG:
		return "the GPU hung on this game's commands";
	case DXGI_ERROR_DEVICE_RESET:
		return "the GPU was reset, commands of another program or a bad one here";
	case DXGI_ERROR_DEVICE_REMOVED:
		return "the GPU was removed, turned off or its driver was updated";
	case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
		return "the video driver failed";
	case DXGI_ERROR_INVALID_CALL:
		return "an invalid call";
	case E_OUTOFMEMORY:
		return "out of memory";
	default:
		return "unknown reason";
	}
}

std::string DeviceLossText::DriverVersion(const LARGE_INTEGER& version)
{
	char text[48] = {};
	sprintf_s(text, "%u.%u.%u.%u", HIWORD(version.HighPart), LOWORD(version.HighPart), HIWORD(version.LowPart),
		LOWORD(version.LowPart));
	return text;
}

const char* DeviceLossText::Operation(D3D12_AUTO_BREADCRUMB_OP operation)
{
	switch (operation)
	{
	case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED:
		return "DrawInstanced";
	case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED:
		return "DrawIndexedInstanced";
	case D3D12_AUTO_BREADCRUMB_OP_DISPATCH:
		return "Dispatch";
	case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION:
		return "CopyBufferRegion";
	case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION:
		return "CopyTextureRegion";
	case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE:
		return "CopyResource";
	case D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCE:
		return "ResolveSubresource";
	case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW:
		return "ClearRenderTargetView";
	case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW:
		return "ClearDepthStencilView";
	case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER:
		return "ResourceBarrier";
	case D3D12_AUTO_BREADCRUMB_OP_PRESENT:
		return "Present";
	default:
		return "other";
	}
}

std::string DeviceLossText::StoppedAt(const D3D12_AUTO_BREADCRUMB_OP* history, UINT count, UINT completed)
{
	if (history == nullptr || completed >= count)
		return {};

	std::string text = std::to_string(completed) + " of " + std::to_string(count) + " done, stopped at " +
		Operation(history[completed]);

	const UINT oldest = completed > kOperationsBefore ? completed - kOperationsBefore : 0;
	for (UINT index = completed; index > oldest; --index)
		text += (index == completed ? " after " : ", ") + std::string(Operation(history[index - 1]));

	return text;
}
