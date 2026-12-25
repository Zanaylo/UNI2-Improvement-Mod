#include "D3D9/Device12/DeviceLossReport.h"

#include "Core/ComRef.h"
#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/logger.h"
#include "D3D9/Device12/DeviceLossText.h"

#include <d3d12.h>
#include <dxgi1_4.h>

#include <atomic>
#include <string>

namespace {

constexpr const char* kSection = "Video";
constexpr const char* kTraceKey = "GpuCrashTrace";
constexpr int kMostLists = 16;
constexpr int kMostAllocations = 16;
constexpr UINT64 kMegabyte = 1024 * 1024;

using CreateDXGIFactory1_t = HRESULT(WINAPI*)(REFIID, void**);
using D3D12GetDebugInterface_t = HRESULT(WINAPI*)(REFIID, void**);

std::atomic<bool> g_reported{ false };
bool g_tracing = false;

bool TraceAsked()
{
	char value[8] = {};
	Ini::GetString(kSection, kTraceKey, "0", value, sizeof(value), Settings::GetIniPath().c_str());
	return value[0] == '1';
}

ComRef<IDXGIAdapter3> AdapterOf(ID3D12Device* device, HMODULE dxgi)
{
	ComRef<IDXGIAdapter3> adapter;
	const auto create = dxgi == nullptr ? nullptr
		: reinterpret_cast<CreateDXGIFactory1_t>(GetProcAddress(dxgi, "CreateDXGIFactory1"));

	ComRef<IDXGIFactory4> factory;
	if (device == nullptr || create == nullptr || FAILED(create(__uuidof(IDXGIFactory4), factory.OutVoid())))
		return adapter;

	factory->EnumAdapterByLuid(device->GetAdapterLuid(), __uuidof(IDXGIAdapter3), adapter.OutVoid());
	return adapter;
}

void LogMemory(ID3D12Device* device, HMODULE dxgi)
{
	MEMORYSTATUSEX memory = {};
	memory.dwLength = sizeof(memory);
	GlobalMemoryStatusEx(&memory);

	DXGI_QUERY_VIDEO_MEMORY_INFO video = {};
	const ComRef<IDXGIAdapter3> adapter = AdapterOf(device, dxgi);
	if (adapter)
		adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video);

	LOG_ERROR("[DeviceLoss] video memory %llu of %llu MB, address space free %llu MB, system memory free %llu MB",
		video.CurrentUsage / kMegabyte, video.Budget / kMegabyte, memory.ullAvailVirtual / kMegabyte,
		memory.ullAvailPhys / kMegabyte);
}

void LogBreadcrumbs(const D3D12_AUTO_BREADCRUMB_NODE* node)
{
	int logged = 0;
	for (; node != nullptr && logged < kMostLists; node = node->pNext)
	{
		const UINT completed = node->pLastBreadcrumbValue != nullptr ? *node->pLastBreadcrumbValue : 0;
		const std::string stopped = DeviceLossText::StoppedAt(node->pCommandHistory, node->BreadcrumbCount, completed);
		if (stopped.empty())
			continue;

		LOG_ERROR("[DeviceLoss] command list 0x%p: %s", static_cast<void*>(node->pCommandList), stopped.c_str());
		++logged;
	}
}

void LogAllocations(const char* what, const D3D12_DRED_ALLOCATION_NODE* node)
{
	for (int logged = 0; node != nullptr && logged < kMostAllocations; node = node->pNext, ++logged)
	{
		LOG_ERROR("[DeviceLoss] %s at the fault: type %d, %s", what, static_cast<int>(node->AllocationType),
			node->ObjectNameA != nullptr ? node->ObjectNameA : "no name");
	}
}

void LogTrace(ID3D12Device* device)
{
	if (!g_tracing)
	{
		LOG_ERROR("[DeviceLoss] to record which command stops the GPU, set %s = 1 under [%s] in %s", kTraceKey, kSection,
			Ini::PathFor(kSection, Settings::GetIniPath().c_str()).c_str());
		return;
	}

	ComRef<ID3D12DeviceRemovedExtendedData> data;
	if (FAILED(device->QueryInterface(__uuidof(ID3D12DeviceRemovedExtendedData), data.OutVoid())))
		return;

	D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs = {};
	if (SUCCEEDED(data->GetAutoBreadcrumbsOutput(&breadcrumbs)))
		LogBreadcrumbs(breadcrumbs.pHeadAutoBreadcrumbNode);

	D3D12_DRED_PAGE_FAULT_OUTPUT fault = {};
	if (FAILED(data->GetPageFaultAllocationOutput(&fault)) || fault.PageFaultVA == 0)
		return;

	LOG_ERROR("[DeviceLoss] page fault address 0x%llx", fault.PageFaultVA);
	LogAllocations("live resource", fault.pHeadExistingAllocationNode);
	LogAllocations("freed resource", fault.pHeadRecentFreedAllocationNode);
}

}

void DeviceLossReport::EnableTrace(HMODULE d3d12)
{
	if (!TraceAsked())
		return;

	const auto getDebug = reinterpret_cast<D3D12GetDebugInterface_t>(GetProcAddress(d3d12, "D3D12GetDebugInterface"));
	ComRef<ID3D12DeviceRemovedExtendedDataSettings> settings;
	const HRESULT result = getDebug == nullptr ? E_NOINTERFACE
		: getDebug(__uuidof(ID3D12DeviceRemovedExtendedDataSettings), settings.OutVoid());

	LOG("[DeviceLoss] GPU trace asked for by %s: 0x%08lx", kTraceKey, static_cast<unsigned long>(result));
	if (FAILED(result))
		return;

	settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
	settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
	g_tracing = true;
}

void DeviceLossReport::LogAdapter(ID3D12Device* device, HMODULE dxgi)
{
	const ComRef<IDXGIAdapter3> adapter = AdapterOf(device, dxgi);
	DXGI_ADAPTER_DESC desc = {};
	if (!adapter || FAILED(adapter->GetDesc(&desc)))
	{
		LOG("[DeviceLoss] the video card could not be read");
		return;
	}

	LARGE_INTEGER driver = {};
	const bool known = SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver));
	LOG("[DeviceLoss] video card: %ls (%04x:%04x), driver %s", desc.Description, desc.VendorId, desc.DeviceId,
		known ? DeviceLossText::DriverVersion(driver).c_str() : "unknown");
}

void DeviceLossReport::Check(ID3D12Device* device, HMODULE dxgi, const char* where, HRESULT result)
{
	if (device == nullptr || g_reported.load(std::memory_order_relaxed))
		return;

	const HRESULT reason = device->GetDeviceRemovedReason();
	if (reason == S_OK || g_reported.exchange(true))
		return;

	LOG_ERROR("[DeviceLoss] the GPU stopped answering, seen at %s (0x%08lx): %s (0x%08lx); the picture stays frozen until the game restarts",
		where, static_cast<unsigned long>(result), DeviceLossText::Reason(reason), static_cast<unsigned long>(reason));
	LogAdapter(device, dxgi);
	LogMemory(device, dxgi);
	LogTrace(device);
}
