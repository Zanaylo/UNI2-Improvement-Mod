#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Batch2D/TextureUpload.h"
#include "D3D9/Device/TextureLocks.h"
#include "D3D9/FrameReplay/FrameCommands.h"
#include "D3D9/FrameReplay/ShadowTargets.h"
#include "D3D9/FrameReplay/TextureAges.h"

#include <Windows.h>
#include <d3d12.h>
#include <d3d9.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace FrameReplay
{
	struct UploadSpent
	{
		int uploads;
		int64_t ticks;
		uint64_t texels;
	};

	class FrameTextures : public Batch2D::ITextureSource, public TextureLocks::IObserver
	{
	public:
		// Keep active battle sprites resident for a minute; textures released by the game are evicted in 2 seconds.
		static constexpr uint32_t kMostIdleTicks = 3600;
		static constexpr uint32_t kDroppedIdleTicks = 120;
		static constexpr int kStagingChunks = 3;
		static constexpr uint64_t kStagingChunkBytes = 4u << 20;

		void Attach(ID3D12Device* device, FrameCommands* uploads, ShadowTargets* shadows);
		void Detach();
		void BeginTick(uint32_t tick);
		void KeepAliveIn(std::vector<ComRef<ID3D12Resource>>* keep) { m_keep = keep; }
		bool Resolve(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity) override;
		void Hold(IDirect3DBaseTexture9* texture) override;
		void Submitted(UINT64 value);
		void EndTick(UINT64 completed);
		void OnLockCall(const TextureLocks::LockCall& call) override;
		UploadSpent TakeSpent();
		int ResidentCount() const { return static_cast<int>(m_resident.size()); }

	private:
		struct Resident
		{
			IDirect3DBaseTexture9* texture;
			ComRef<ID3D12Resource> resource;
			uint32_t lastUseTick = 0;
			uint32_t keptTick = UINT32_MAX;
		};

		struct Staging
		{
			std::unique_ptr<Batch2D::TextureUpload> upload;
			UINT64 value;
		};

		struct StagingChunk
		{
			ComRef<ID3D12Resource> buffer;
			uint8_t* mapped = nullptr;
			uint64_t cursor = 0;
			UINT64 value = 0;
			bool usedThisSubmit = false;
		};

		struct RetiredResource
		{
			ComRef<ID3D12Resource> resource;
			UINT64 value;
		};

		bool AcquireStaging(uint64_t bytes, Batch2D::StagingSlice& slice, int& chunkIndex);
		bool Upload(IDirect3DTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity);
		bool Shadowed(IDirect3DTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity);
		void Keep(ID3D12Resource* resource);
		void TakeWrites();
		void ForgetIdle();
		void ForgetDropped();
		void Forget(const void* texture);

		ID3D12Device* m_device = nullptr;
		FrameCommands* m_uploads = nullptr;
		ShadowTargets* m_shadows = nullptr;
		std::vector<ComRef<ID3D12Resource>>* m_keep = nullptr;
		TextureAges m_ages{ kMostIdleTicks };
		std::unordered_map<const void*, Resident> m_resident;
		std::vector<Staging> m_staging;
		std::vector<RetiredResource> m_retired;
		StagingChunk m_chunks[kStagingChunks] = {};
		std::vector<IDirect3DBaseTexture9*> m_held;
		SRWLOCK m_writesLock = SRWLOCK_INIT;
		std::vector<const void*> m_writes;
		std::atomic<bool> m_written{ false };
		uint32_t m_tick = 0;
		UploadSpent m_spent = {};
	};
}
