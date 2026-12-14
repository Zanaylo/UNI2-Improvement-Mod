#include "D3D9/FrameReplay/FrameGeometry.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Stage3D/IndexSpan.h"

#include <algorithm>
#include <cstring>

namespace FrameReplay {

namespace {

constexpr int kForgetPerTick = 16;
constexpr uint32_t kDropScanPeriod = 30;
constexpr UINT kTriangleIndices = 3;
constexpr UINT kLongIndexBytes = 4;
constexpr UINT kShortIndexBytes = 2;

bool DroppedByGame(IDirect3DResource9* buffer)
{
	buffer->AddRef();
	return buffer->Release() == 1;
}

bool IsDynamic(DWORD usage)
{
	return (usage & D3DUSAGE_DYNAMIC) != 0;
}

}

void FrameGeometry::Detach()
{
	EndTick(UINT64_MAX);
	for (auto& resident : m_resident)
		resident.second.buffer->Release();

	m_resident.clear();
	m_residency.Clear();
	m_retired.clear();
	m_keep = nullptr;
	m_device = nullptr;
}

void FrameGeometry::BeginTick(uint32_t tick)
{
	m_tick = tick;
	ForgetIdle();
	if (m_tick % kDropScanPeriod == 0)
		ForgetDropped();
}

void FrameGeometry::Submitted(UINT64 value)
{
	if (value == 0)
		return;

	for (RetiredResource& retired : m_retired)
	{
		if (retired.value == 0)
			retired.value = value;
	}
}

void FrameGeometry::EndTick(UINT64 completed)
{
	size_t kept = 0;
	for (RetiredResource& retired : m_retired)
	{
		if (retired.value != 0 && retired.value <= completed)
			continue;

		m_retired[kept++] = std::move(retired);
	}
	m_retired.resize(kept);
}

bool FrameGeometry::Resolve(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, uint32_t stride,
	Batch2D::ResidentGeometry& geometry)
{
	if (m_device == nullptr || call.type != D3DPT_TRIANGLELIST || call.baseVertex < 0)
		return false;

	ComRef<IDirect3DVertexBuffer9> vertices;
	UINT offset = 0;
	UINT streamStride = 0;
	if (FAILED(device->GetStreamSource(0, vertices.Out(), &offset, &streamStride)) || !vertices || streamStride != stride)
		return false;

	ComRef<IDirect3DIndexBuffer9> indices;
	if (FAILED(device->GetIndices(indices.Out())) || !indices)
		return false;

	D3DVERTEXBUFFER_DESC vertexDesc = {};
	D3DINDEXBUFFER_DESC indexDesc = {};
	if (FAILED(vertices->GetDesc(&vertexDesc)) || FAILED(indices->GetDesc(&indexDesc)) || offset >= vertexDesc.Size)
		return false;

	const bool longIndices = indexDesc.Format == D3DFMT_INDEX32;
	const UINT indexBytes = longIndices ? kLongIndexBytes : kShortIndexBytes;
	if (!Stage3D::IndexRunFits(call.startIndex, call.primitiveCount * kTriangleIndices, indexBytes, indexDesc.Size))
		return false;

	ID3D12Resource* const vertexCopy = ResidentCopy(vertices.Get(), vertexDesc.Size, IsDynamic(vertexDesc.Usage));
	if (vertexCopy == nullptr)
		return false;

	ID3D12Resource* const indexCopy = ResidentCopy(indices.Get(), indexDesc.Size, IsDynamic(indexDesc.Usage));
	if (indexCopy == nullptr)
		return false;

	geometry.vertices = { vertexCopy->GetGPUVirtualAddress() + offset, vertexDesc.Size - offset, stride };
	geometry.indices = { indexCopy->GetGPUVirtualAddress(), indexDesc.Size / indexBytes * indexBytes,
		longIndices ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT };
	geometry.startIndex = call.startIndex;
	geometry.baseVertex = call.baseVertex;
	return true;
}

ID3D12Resource* FrameGeometry::ResidentCopy(IDirect3DResource9* buffer, UINT size, bool dynamic)
{
	ComRef<IBufferContent> content;
	if (size == 0 || FAILED(buffer->QueryInterface(__uuidof(IBufferContent), content.OutVoid())))
		return nullptr;

	const BufferAction action = m_residency.Touch(buffer, content->WriteCount(), dynamic, m_tick);
	auto found = m_resident.find(buffer);
	if (action == BufferAction::Bypass)
	{
		if (found != m_resident.end())
		{
			found->second.lastUseTick = m_tick;
			Retire(found->second.resource);
		}
		return nullptr;
	}

	if (found == m_resident.end())
	{
		buffer->AddRef();
		found = m_resident.emplace(buffer, Resident{ buffer }).first;
	}

	Resident& resident = found->second;
	if (action == BufferAction::Upload || !resident.resource)
	{
		ComRef<ID3D12Resource> copy = Upload(*content.Get(), size);
		if (!copy)
		{
			m_residency.Erase(buffer);
			Forget(buffer);
			return nullptr;
		}

		Retire(resident.resource);
		resident.resource = std::move(copy);
		resident.keptTick = UINT32_MAX;
	}

	resident.lastUseTick = m_tick;
	Keep(resident);
	return resident.resource.Get();
}

ComRef<ID3D12Resource> FrameGeometry::Upload(IBufferContent& content, UINT size)
{
	ComRef<ID3D12Resource> copy;
	uint8_t* mapped = nullptr;
	const D3D12_RANGE nothingRead = { 0, 0 };
	if (FAILED(Batch2D::CreateBuffer(m_device, D3D12_HEAP_TYPE_UPLOAD, size, D3D12_RESOURCE_STATE_GENERIC_READ, copy)) ||
		FAILED(copy->Map(0, &nothingRead, reinterpret_cast<void**>(&mapped))))
		return {};

	const UINT filled = (std::min)(size, content.ByteCount());
	if (filled != 0)
		memcpy(mapped, content.Bytes(), filled);
	if (filled < size)
		memset(mapped + filled, 0, size - filled);

	copy->Unmap(0, nullptr);
	++m_spent.uploads;
	m_spent.bytes += size;
	return copy;
}

void FrameGeometry::Retire(ComRef<ID3D12Resource>& resource)
{
	if (resource)
		m_retired.push_back({ std::move(resource), 0 });
}

void FrameGeometry::Keep(Resident& resident)
{
	if (m_keep == nullptr || resident.keptTick == m_tick)
		return;

	resident.keptTick = m_tick;
	m_keep->push_back(ComRef<ID3D12Resource>::Share(resident.resource.Get()));
}

void FrameGeometry::ForgetIdle()
{
	const void* idle[kForgetPerTick] = {};
	const int count = m_residency.TakeIdle(m_tick, idle, kForgetPerTick);
	for (int index = 0; index < count; ++index)
		Forget(idle[index]);
}

void FrameGeometry::ForgetDropped()
{
	const void* dropped[kForgetPerTick] = {};
	int count = 0;
	for (const auto& entry : m_resident)
	{
		if (count >= kForgetPerTick)
			break;

		if (m_tick - entry.second.lastUseTick < kDroppedIdleTicks)
			continue;

		if (DroppedByGame(entry.second.buffer))
			dropped[count++] = entry.first;
	}

	for (int index = 0; index < count; ++index)
	{
		m_residency.Erase(dropped[index]);
		Forget(dropped[index]);
	}
}

void FrameGeometry::Forget(const void* buffer)
{
	const auto found = m_resident.find(buffer);
	if (found == m_resident.end())
		return;

	Retire(found->second.resource);
	found->second.buffer->Release();
	m_resident.erase(found);
}

GeometrySpent FrameGeometry::TakeSpent()
{
	const GeometrySpent spent = m_spent;
	m_spent = {};
	return spent;
}

}
