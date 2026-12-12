#include "D3D9/Batch2D/UploadBuffer.h"

#include "D3D9/Batch2D/D3D12Resources.h"

namespace Batch2D {

bool UploadBuffer::Create(ID3D12Device* device)
{
	const D3D12_RANGE nothingRead = { 0, 0 };
	return SUCCEEDED(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, m_capacity, D3D12_RESOURCE_STATE_GENERIC_READ, m_buffer)) &&
		SUCCEEDED(m_buffer->Map(0, &nothingRead, reinterpret_cast<void**>(&m_mapped)));
}

bool UploadBuffer::Reserve(uint64_t bytes, uint8_t*& mapped, D3D12_GPU_VIRTUAL_ADDRESS& address)
{
	uint64_t offset = 0;
	if (m_mapped == nullptr || !m_arena.Reserve(bytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, offset))
		return false;

	mapped = m_mapped + offset;
	address = m_buffer->GetGPUVirtualAddress() + offset;
	return true;
}

}
