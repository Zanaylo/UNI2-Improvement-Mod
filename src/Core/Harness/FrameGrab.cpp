#include "Core/Harness/FrameGrab.h"

#include "Core/ComRef.h"
#include "Core/Formats/PngImage.h"
#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/FrameReplay/FrameReplay.h"
#include "D3D9/Present12/ResourceBarrier.h"

#include <d3d12.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

struct Frame
{
	int width = 0;
	int height = 0;
	std::vector<uint8_t> bgra;
	std::string error;
};

std::atomic<bool> g_wanted{ false };

std::mutex g_lock;
std::condition_variable g_ready;
bool g_done = false;
Frame g_frame;

bool IsReadableFormat(D3DFORMAT format)
{
	return format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8;
}

bool Fail(Frame& frame, const char* what, HRESULT result)
{
	char text[96] = {};
	sprintf_s(text, "%s failed (0x%08lx)", what, static_cast<unsigned long>(result));
	frame.error = text;
	return false;
}

bool CopyRows(IDirect3DSurface9* surface, const D3DSURFACE_DESC& desc, Frame& frame)
{
	D3DLOCKED_RECT locked = {};
	const HRESULT result = surface->LockRect(&locked, nullptr, D3DLOCK_READONLY);
	if (FAILED(result))
		return Fail(frame, "LockRect", result);

	frame.width = static_cast<int>(desc.Width);
	frame.height = static_cast<int>(desc.Height);
	frame.bgra.resize(static_cast<size_t>(desc.Width) * desc.Height * 4);

	const size_t rowBytes = static_cast<size_t>(desc.Width) * 4;

	for (UINT row = 0; row < desc.Height; ++row)
	{
		memcpy(&frame.bgra[row * rowBytes], static_cast<const uint8_t*>(locked.pBits) + row * locked.Pitch,
			rowBytes);
	}

	surface->UnlockRect();
	return true;
}

bool ReadBackBuffer(IDirect3DDevice9* device, Frame& frame)
{
	ComRef<IDirect3DSurface9> back;
	HRESULT result = device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, back.Out());
	if (FAILED(result))
		return Fail(frame, "GetBackBuffer", result);

	D3DSURFACE_DESC desc = {};
	back->GetDesc(&desc);

	if (!IsReadableFormat(desc.Format))
	{
		char text[64] = {};
		sprintf_s(text, "back buffer format %d is not 32-bit RGB", static_cast<int>(desc.Format));
		frame.error = text;
		return false;
	}

	IDirect3DSurface9* source = back.Get();
	ComRef<IDirect3DSurface9> resolved;

	if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
	{
		result = device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE,
			resolved.Out(), nullptr);
		if (FAILED(result))
			return Fail(frame, "CreateRenderTarget", result);

		result = device->StretchRect(back.Get(), nullptr, resolved.Get(), nullptr, D3DTEXF_NONE);
		if (FAILED(result))
			return Fail(frame, "StretchRect", result);

		source = resolved.Get();
	}

	ComRef<IDirect3DSurface9> copy;
	result = device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM,
		copy.Out(), nullptr);
	if (FAILED(result))
		return Fail(frame, "CreateOffscreenPlainSurface", result);

	result = device->GetRenderTargetData(source, copy.Get());
	if (FAILED(result))
		return Fail(frame, "GetRenderTargetData", result);

	return CopyRows(copy.Get(), desc, frame);
}

bool WritePng(const std::string& path, const Frame& frame, std::string& outReply)
{
	std::vector<uint8_t> png;
	if (!PngImage::Encode(frame.width, frame.height, frame.bgra, png))
	{
		outReply = "error png encode failed";
		return false;
	}

	FILE* file = nullptr;
	if (fopen_s(&file, path.c_str(), "wb") != 0 || file == nullptr)
	{
		outReply = "error cannot write " + path;
		return false;
	}

	const bool written = fwrite(png.data(), 1, png.size(), file) == png.size();
	fclose(file);

	if (!written)
	{
		outReply = "error short write " + path;
		return false;
	}

	char text[48] = {};
	sprintf_s(text, "ok %dx%d ", frame.width, frame.height);
	outReply = text + path;
	return true;
}

}

bool FrameGrab::Capture(const std::string& path, DWORD timeoutMs, std::string& outReply)
{
	Frame frame;

	{
		std::unique_lock<std::mutex> lock(g_lock);

		g_done = false;
		g_wanted.store(true, std::memory_order_release);

		if (!g_ready.wait_for(lock, std::chrono::milliseconds(timeoutMs), [] { return g_done; }))
		{
			g_wanted.store(false, std::memory_order_release);
			outReply = "error no frame was presented in time (is the window minimised?)";
			return false;
		}

		frame = std::move(g_frame);
	}

	if (!frame.error.empty())
	{
		outReply = "error " + frame.error;
		return false;
	}

	return WritePng(path, frame, outReply);
}

bool ReadBackD3D12(Frame& frame)
{
	ID3D12Device* const device = D3D9On12::Device();
	ID3D12CommandQueue* const queue = D3D9On12::Queue();
	uint32_t serial = 0;
	ID3D12Resource* const picture = FrameReplay::CurrentPicture(serial);
	if (device == nullptr || queue == nullptr || picture == nullptr)
	{
		frame.error = "no native D3D12 frame is available yet";
		return false;
	}

	const D3D12_RESOURCE_DESC desc = picture->GetDesc();
	D3D12_RESOURCE_DESC resolvedDesc = desc;
	resolvedDesc.SampleDesc.Count = 1;
	resolvedDesc.SampleDesc.Quality = 0;
	resolvedDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	UINT rows = 0;
	UINT64 rowBytes = 0;
	UINT64 totalBytes = 0;
	device->GetCopyableFootprints(&resolvedDesc, 0, 1, 0, &footprint, &rows, &rowBytes, &totalBytes);

	ComRef<ID3D12Resource> readback;
	HRESULT result = Batch2D::CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, totalBytes,
		D3D12_RESOURCE_STATE_COPY_DEST, readback);
	if (FAILED(result))
		return Fail(frame, "CreateReadbackBuffer", result);

	ComRef<ID3D12Resource> resolved;
	const bool multisampled = desc.SampleDesc.Count > 1;
	if (multisampled)
	{
		result = Batch2D::CreateTexture(device, resolvedDesc, D3D12_RESOURCE_STATE_RESOLVE_DEST, resolved);
		if (FAILED(result))
			return Fail(frame, "CreateResolveTexture", result);
	}

	ComRef<ID3D12CommandAllocator> allocator;
	ComRef<ID3D12GraphicsCommandList> list;
	ComRef<ID3D12Fence> fence;
	if (FAILED(result = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), allocator.OutVoid())) ||
		FAILED(result = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, __uuidof(ID3D12GraphicsCommandList), list.OutVoid())) ||
		FAILED(result = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), fence.OutVoid())))
	{
		return Fail(frame, "CreateReadbackCommands", result);
	}

	ID3D12Resource* copySource = picture;
	if (multisampled)
	{
		const D3D12_RESOURCE_BARRIER toResolve = Transition(picture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
		list->ResourceBarrier(1, &toResolve);
		list->ResolveSubresource(resolved.Get(), 0, picture, 0, resolvedDesc.Format);
		const D3D12_RESOURCE_BARRIER afterResolve[] = {
			Transition(picture, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_COMMON),
			Transition(resolved.Get(), D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE)
		};
		list->ResourceBarrier(2, afterResolve);
		copySource = resolved.Get();
	}
	else
	{
		const D3D12_RESOURCE_BARRIER toCopy = Transition(picture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
		list->ResourceBarrier(1, &toCopy);
	}

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = readback.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	dst.PlacedFootprint = footprint;

	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = copySource;
	src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

	list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	if (!multisampled)
	{
		const D3D12_RESOURCE_BARRIER toCommon = Transition(picture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
		list->ResourceBarrier(1, &toCommon);
	}

	list->Close();
	ID3D12CommandList* lists[] = { list.Get() };
	queue->ExecuteCommandLists(1, lists);
	queue->Signal(fence.Get(), 1);
	if (fence->GetCompletedValue() < 1)
	{
		HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
		if (ev != nullptr)
		{
			fence->SetEventOnCompletion(1, ev);
			WaitForSingleObject(ev, 5000);
			CloseHandle(ev);
		}
	}

	uint8_t* mapped = nullptr;
	result = readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
	if (FAILED(result))
		return Fail(frame, "MapReadback", result);

	frame.width = static_cast<int>(desc.Width);
	frame.height = static_cast<int>(desc.Height);
	const size_t dstPitch = static_cast<size_t>(desc.Width) * 4;
	frame.bgra.resize(dstPitch * desc.Height);
	for (UINT row = 0; row < desc.Height; ++row)
	{
		memcpy(&frame.bgra[row * dstPitch],
			mapped + footprint.Offset + static_cast<size_t>(row) * footprint.Footprint.RowPitch, dstPitch);
	}

	readback->Unmap(0, nullptr);
	return true;
}

void FrameGrab::OnPresent(IDirect3DDevice9* device)
{
	if (!g_wanted.exchange(false, std::memory_order_acq_rel))
		return;

	Frame frame;
	if (D3D9On12::IsNative())
		ReadBackD3D12(frame);
	else
		ReadBackBuffer(device, frame);

	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_frame = std::move(frame);
		g_done = true;
	}

	g_ready.notify_all();
}
