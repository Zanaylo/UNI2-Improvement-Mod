#pragma once

#include "Core/ComRef.h"
#include "D3D9/Device12/BufferContent.h"
#include "D3D9/FrameReplay/BufferResidency.h"
#include "D3D9/Stage3D/GeometrySource.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace FrameReplay
{
	struct GeometrySpent
	{
		int uploads;
		uint64_t bytes;
	};

	class FrameGeometry : public Stage3D::IGeometrySource
	{
	public:
		static constexpr uint32_t kMostIdleTicks = 3600;
		static constexpr uint32_t kDroppedIdleTicks = 120;
		static constexpr uint32_t kMostRewrites = 2;

		void Attach(ID3D12Device* device) { m_device = device; }
		void Detach();
		void BeginTick(uint32_t tick);
		void KeepAliveIn(std::vector<ComRef<ID3D12Resource>>* keep) { m_keep = keep; }
		void Submitted(UINT64 value);
		void EndTick(UINT64 completed);
		bool Resolve(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, uint32_t stride,
			Batch2D::ResidentGeometry& geometry) override;
		GeometrySpent TakeSpent();
		int ResidentCount() const { return static_cast<int>(m_resident.size()); }

	private:
		struct Resident
		{
			IDirect3DResource9* buffer;
			ComRef<ID3D12Resource> resource;
			uint32_t lastUseTick = 0;
			uint32_t keptTick = UINT32_MAX;
		};

		struct RetiredResource
		{
			ComRef<ID3D12Resource> resource;
			UINT64 value;
		};

		ID3D12Resource* ResidentCopy(IDirect3DResource9* buffer, UINT size, bool dynamic);
		ComRef<ID3D12Resource> Upload(IBufferContent& content, UINT size);
		void Retire(ComRef<ID3D12Resource>& resource);
		void Keep(Resident& resident);
		void ForgetIdle();
		void ForgetDropped();
		void Forget(const void* buffer);

		ID3D12Device* m_device = nullptr;
		std::vector<ComRef<ID3D12Resource>>* m_keep = nullptr;
		BufferResidency m_residency{ kMostIdleTicks, kMostRewrites };
		std::unordered_map<const void*, Resident> m_resident;
		std::vector<RetiredResource> m_retired;
		uint32_t m_tick = 0;
		GeometrySpent m_spent = {};
	};
}
