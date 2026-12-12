#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/UploadArena.h"

#include <d3d12.h>

#include <cstdint>

namespace Batch2D
{
	class UploadBuffer
	{
	public:
		explicit UploadBuffer(uint64_t capacity) : m_arena(capacity), m_capacity(capacity) {}

		bool Create(ID3D12Device* device);
		bool Reserve(uint64_t bytes, uint8_t*& mapped, D3D12_GPU_VIRTUAL_ADDRESS& address);
		void Reset() { m_arena.Reset(); }
		uint64_t Left() const { return m_arena.Left(); }

	private:
		UploadArena m_arena;
		uint64_t m_capacity;
		ComRef<ID3D12Resource> m_buffer;
		uint8_t* m_mapped = nullptr;
	};
}
