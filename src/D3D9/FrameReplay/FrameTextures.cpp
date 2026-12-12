#include "D3D9/FrameReplay/FrameTextures.h"

#include "D3D9/Batch2D/D3D12Resources.h"
#include "D3D9/Device/D3D9On12.h"

#include <cstdio>
#include <new>

namespace FrameReplay {

namespace {

constexpr int kForgetPerTick = 16;
constexpr uint32_t kDropScanPeriod = 30;

struct ExclusiveSrwGuard
{
	explicit ExclusiveSrwGuard(SRWLOCK& lock) : m_lock(lock) { AcquireSRWLockExclusive(&m_lock); }
	~ExclusiveSrwGuard() { ReleaseSRWLockExclusive(&m_lock); }
	SRWLOCK& m_lock;
};

uint64_t AlignUp(uint64_t value, uint64_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

bool DroppedByGame(IDirect3DBaseTexture9* texture)
{
	texture->AddRef();
	return texture->Release() == 1;
}

}

void FrameTextures::Attach(ID3D12Device* device, FrameCommands* uploads, ShadowTargets* shadows)
{
	m_device = device;
	m_uploads = uploads;
	m_shadows = shadows;
	TextureLocks::AddObserver(this);
}

void FrameTextures::Detach()
{
	TextureLocks::RemoveObserver(this);
	EndTick(UINT64_MAX);
	for (auto& resident : m_resident)
		resident.second.texture->Release();

	m_resident.clear();
	m_ages.Clear();
	m_staging.clear();
	m_retired.clear();
	for (StagingChunk& chunk : m_chunks)
	{
		if (chunk.buffer && chunk.mapped != nullptr)
			chunk.buffer->Unmap(0, nullptr);
		chunk.buffer.Reset();
		chunk.mapped = nullptr;
		chunk.cursor = 0;
		chunk.value = 0;
		chunk.usedThisSubmit = false;
	}
	m_keep = nullptr;
}

void FrameTextures::BeginTick(uint32_t tick)
{
	m_tick = tick;
	TakeWrites();
	ForgetIdle();
	if (m_tick % kDropScanPeriod == 0)
		ForgetDropped();
}

bool FrameTextures::AcquireStaging(uint64_t bytes, Batch2D::StagingSlice& slice, int& chunkIndex)
{
	chunkIndex = -1;
	if (bytes == 0 || bytes > kStagingChunkBytes || m_device == nullptr)
		return false;

	const uint64_t alignedBytes = AlignUp(bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
	for (int i = 0; i < kStagingChunks; ++i)
	{
		StagingChunk& chunk = m_chunks[i];
		if (!chunk.buffer)
		{
			const D3D12_RANGE nothingRead = { 0, 0 };
			if (FAILED(Batch2D::CreateBuffer(m_device, D3D12_HEAP_TYPE_UPLOAD, kStagingChunkBytes,
					D3D12_RESOURCE_STATE_GENERIC_READ, chunk.buffer)) ||
				FAILED(chunk.buffer->Map(0, &nothingRead, reinterpret_cast<void**>(&chunk.mapped))))
			{
				chunk.buffer.Reset();
				chunk.mapped = nullptr;
				return false;
			}
			chunk.cursor = 0;
			chunk.value = 0;
			chunk.usedThisSubmit = false;
		}

		if (chunk.value != 0 && !chunk.usedThisSubmit)
			continue;

		const uint64_t start = AlignUp(chunk.cursor, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
		if (start + alignedBytes <= kStagingChunkBytes)
		{
			slice.buffer = chunk.buffer.Get();
			slice.mapped = chunk.mapped;
			slice.offset = start;
			slice.size = kStagingChunkBytes - start;
			chunkIndex = i;
			return true;
		}
	}

	return false;
}

bool FrameTextures::Resolve(IDirect3DBaseTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity)
{
	resource = nullptr;
	if (texture == nullptr)
		return true;

	if (texture->GetType() != D3DRTYPE_TEXTURE)
	{
		sprintf_s(reason, capacity, "a texture of type %d is not a 2D texture", static_cast<int>(texture->GetType()));
		return false;
	}

	IDirect3DTexture9* plain = static_cast<IDirect3DTexture9*>(texture);
	D3DSURFACE_DESC desc = {};
	const bool hasDesc = SUCCEEDED(plain->GetLevelDesc(0, &desc));
	const bool renderTarget = hasDesc && (desc.Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0;
	const bool lockable = !renderTarget && hasDesc &&
		(D3D9On12::IsNative() || desc.Pool == D3DPOOL_MANAGED || desc.Pool == D3DPOOL_SYSTEMMEM ||
		(desc.Usage & D3DUSAGE_DYNAMIC) != 0);
	if (lockable)
		return Upload(plain, resource, reason, capacity);

	const bool resolved = Shadowed(plain, resource, reason, capacity);
	if (resolved)
		Keep(resource);

	return resolved;
}

bool FrameTextures::Upload(IDirect3DTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity)
{
	TakeWrites();
	auto known = m_resident.find(texture);
	if (known != m_resident.end() && !m_ages.NeedsUpload(texture))
	{
		m_ages.Used(texture, m_tick);
		known->second.lastUseTick = m_tick;
		resource = known->second.resource.Get();
		if (known->second.keptTick != m_tick)
		{
			known->second.keptTick = m_tick;
			Keep(resource);
		}
		return true;
	}

	ID3D12GraphicsCommandList* const list = m_uploads != nullptr ? m_uploads->List() : nullptr;
	if (list == nullptr)
	{
		sprintf_s(reason, capacity, "no upload command list");
		return false;
	}

	ID3D12Resource* const existing = known != m_resident.end() ? known->second.resource.Get() : nullptr;
	const uint64_t neededBytes = Batch2D::TextureUpload::MeasureBytes(m_device, texture);
	Batch2D::StagingSlice slice = {};
	int chunkIndex = -1;
	const bool hasSlice = AcquireStaging(neededBytes, slice, chunkIndex);

	LARGE_INTEGER start = {};
	LARGE_INTEGER end = {};
	QueryPerformanceCounter(&start);
	uint64_t usedBytes = 0;
	auto upload = std::make_unique<Batch2D::TextureUpload>();
	if (!upload->RecordInto(m_device, list, texture, existing, hasSlice ? &slice : nullptr, &usedBytes, reason, capacity))
		return false;

	QueryPerformanceCounter(&end);
	if (hasSlice && chunkIndex >= 0 && usedBytes > 0)
	{
		StagingChunk& chunk = m_chunks[chunkIndex];
		chunk.cursor = slice.offset + AlignUp(usedBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
		chunk.usedThisSubmit = true;
	}

	D3DSURFACE_DESC desc = {};
	texture->GetLevelDesc(0, &desc);
	m_spent.uploads += 1;
	m_spent.ticks += end.QuadPart - start.QuadPart;
	m_spent.texels += static_cast<uint64_t>(desc.Width) * desc.Height;

	if (known == m_resident.end())
	{
		texture->AddRef();
		known = m_resident.emplace(texture, Resident{ texture, {}, m_tick, UINT32_MAX }).first;
	}
	else if (known->second.resource && known->second.resource.Get() != upload->Texture())
	{
		m_retired.push_back({ std::move(known->second.resource), 0 });
	}

	known->second.resource = ComRef<ID3D12Resource>::Share(upload->Texture());
	known->second.lastUseTick = m_tick;
	resource = upload->Texture();
	if (known->second.keptTick != m_tick)
	{
		known->second.keptTick = m_tick;
		Keep(resource);
	}
	m_ages.Uploaded(texture, m_tick);
	if (upload->UsedTransientStaging())
		m_staging.push_back({ std::move(upload), 0 });
	return true;
}

bool FrameTextures::Shadowed(IDirect3DTexture9* texture, ID3D12Resource*& resource, char* reason, size_t capacity)
{
	ComRef<IDirect3DSurface9> surface;
	if (FAILED(texture->GetSurfaceLevel(0, surface.Out())))
	{
		sprintf_s(reason, capacity, "the render-target texture has no top level");
		return false;
	}

	Shadow* shadow = m_shadows->Adopt(surface.Get(), reason, capacity);
	if (shadow == nullptr)
		return false;

	m_shadows->NoteFirstUse(*shadow, false);
	m_shadows->Transition(*shadow, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	resource = shadow->resource.Get();
	return true;
}

void FrameTextures::Keep(ID3D12Resource* resource)
{
	if (m_keep != nullptr && resource != nullptr)
		m_keep->push_back(ComRef<ID3D12Resource>::Share(resource));
}

void FrameTextures::Hold(IDirect3DBaseTexture9* texture)
{
	if (texture != nullptr)
		m_held.push_back(texture);
}

void FrameTextures::Submitted(UINT64 value)
{
	if (value == 0)
		return;

	for (Staging& staging : m_staging)
	{
		if (staging.value == 0)
			staging.value = value;
	}

	for (RetiredResource& retired : m_retired)
	{
		if (retired.value == 0)
			retired.value = value;
	}

	for (StagingChunk& chunk : m_chunks)
	{
		if (chunk.usedThisSubmit)
		{
			chunk.value = value;
			chunk.usedThisSubmit = false;
		}
	}
}

void FrameTextures::EndTick(UINT64 completed)
{
	for (IDirect3DBaseTexture9* texture : m_held)
		texture->Release();

	m_held.clear();

	size_t kept = 0;
	for (Staging& staging : m_staging)
	{
		if (staging.value != 0 && staging.value <= completed)
			continue;

		m_staging[kept++] = std::move(staging);
	}
	m_staging.resize(kept);

	size_t keptRetired = 0;
	for (RetiredResource& retired : m_retired)
	{
		if (retired.value != 0 && retired.value <= completed)
			continue;

		m_retired[keptRetired++] = std::move(retired);
	}
	m_retired.resize(keptRetired);

	for (StagingChunk& chunk : m_chunks)
	{
		if (chunk.value != 0 && chunk.value <= completed && !chunk.usedThisSubmit)
		{
			chunk.cursor = 0;
			chunk.value = 0;
		}
	}
}

void FrameTextures::OnLockCall(const TextureLocks::LockCall& call)
{
	if (call.unlock || (call.flags & D3DLOCK_READONLY) != 0)
		return;

	try
	{
		ExclusiveSrwGuard guard(m_writesLock);
		m_writes.push_back(call.texture);
		m_written.store(true, std::memory_order_release);
	}
	catch (const std::bad_alloc&)
	{
	}
}

void FrameTextures::TakeWrites()
{
	if (!m_written.load(std::memory_order_acquire))
		return;

	ExclusiveSrwGuard guard(m_writesLock);
	for (const void* texture : m_writes)
		m_ages.Written(texture);

	m_writes.clear();
	m_written.store(false, std::memory_order_release);
}

void FrameTextures::ForgetIdle()
{
	const void* idle[kForgetPerTick] = {};
	const int count = m_ages.TakeIdle(m_tick, idle, kForgetPerTick);
	for (int index = 0; index < count; ++index)
		Forget(idle[index]);
}

void FrameTextures::ForgetDropped()
{
	const void* dropped[kForgetPerTick] = {};
	int count = 0;
	for (const auto& entry : m_resident)
	{
		if (count >= kForgetPerTick)
			break;

		if (m_tick - entry.second.lastUseTick < kDroppedIdleTicks)
			continue;

		if (DroppedByGame(entry.second.texture))
			dropped[count++] = entry.first;
	}

	for (int index = 0; index < count; ++index)
	{
		m_ages.Erase(dropped[index]);
		Forget(dropped[index]);
	}
}

void FrameTextures::Forget(const void* texture)
{
	const auto found = m_resident.find(texture);
	if (found == m_resident.end())
		return;

	found->second.texture->Release();
	m_resident.erase(found);
}

UploadSpent FrameTextures::TakeSpent()
{
	const UploadSpent spent = m_spent;
	m_spent = {};
	return spent;
}

}
