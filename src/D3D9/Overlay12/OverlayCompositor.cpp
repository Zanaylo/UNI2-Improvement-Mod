#include "D3D9/Overlay12/OverlayCompositor.h"

#include "Core/logger.h"
#include "D3D9/Batch2D/TextureFormat.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/TextureLocks.h"
#include "D3D9/Draw/QuadRenderer.h"
#include "D3D9/Overlay12/OverlayRenderer.h"
#include "D3D9/Present12/OwnPresenter.h"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <new>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Overlay12 {

namespace {

constexpr uint32_t kIdleEvictFrames = 600;
constexpr uint32_t kEvictCheckEvery = 60;
constexpr size_t kStatusSize = 256;
constexpr size_t kMaxDirtyQueue = 2048;
constexpr size_t kMaxPendingOpBytes = 64u << 20;

struct ExclusiveSrwGuard
{
	SRWLOCK& lock;
	explicit ExclusiveSrwGuard(SRWLOCK& value) : lock(value) { AcquireSRWLockExclusive(&lock); }
	~ExclusiveSrwGuard() { ReleaseSRWLockExclusive(&lock); }
	ExclusiveSrwGuard(const ExclusiveSrwGuard&) = delete;
	ExclusiveSrwGuard& operator=(const ExclusiveSrwGuard&) = delete;
};

struct TrackedD3D9Texture
{
	uint32_t lastFrame = 0;
	bool uploaded = false;
};

enum class TextureOpKind : uint8_t
{
	Upload,
	SubUpload,
	Delete,
};

struct TextureOp
{
	TextureOpKind kind = TextureOpKind::Delete;
	uint64_t id = 0;
	TextureUploadData upload;
	TextureSubUpload subUpload;

	size_t ByteCount() const
	{
		if (kind == TextureOpKind::Upload)
			return upload.pixels.size();
		if (kind == TextureOpKind::SubUpload)
			return subUpload.pixels.size();
		return 0;
	}
};

class LockObserver final : public TextureLocks::IObserver
{
public:
	void OnLockCall(const TextureLocks::LockCall& call) override;
	void Drain(std::vector<const void*>& out);
	void Clear();

private:
	SRWLOCK m_lock = SRWLOCK_INIT;
	std::vector<const void*> m_dirty;
	std::atomic<bool> m_hasDirty{ false };
};

void LockObserver::OnLockCall(const TextureLocks::LockCall& call)
{
	if (call.texture == nullptr || call.unlock || (call.flags & D3DLOCK_READONLY) != 0)
		return;

	if (!IsEnabled())
		return;

	ExclusiveSrwGuard guard(m_lock);
	if (m_dirty.size() >= kMaxDirtyQueue)
		return;

	try
	{
		m_dirty.push_back(call.texture);
		m_hasDirty.store(true, std::memory_order_release);
	}
	catch (const std::bad_alloc&)
	{
	}
}

void LockObserver::Drain(std::vector<const void*>& out)
{
	out.clear();
	if (!m_hasDirty.load(std::memory_order_acquire))
		return;

	ExclusiveSrwGuard guard(m_lock);
	out.swap(m_dirty);
	m_hasDirty.store(false, std::memory_order_release);
}

void LockObserver::Clear()
{
	ExclusiveSrwGuard guard(m_lock);
	m_dirty.clear();
	m_hasDirty.store(false, std::memory_order_release);
}

LockObserver g_lockObserver;
bool g_observerInstalled = false;
bool g_recording = false;
std::atomic<bool> g_rendererFailed{ false };
uint32_t g_frame = 0;
uint32_t g_nextNativeIndex = 1;

std::unordered_map<const void*, TrackedD3D9Texture> g_d3d9Textures;
std::vector<const void*> g_dirtyScratch;

OverlaySnapshot g_write;
OverlaySnapshot g_ready;
OverlaySnapshot g_read;

std::vector<TextureOp> g_stageOps;

SRWLOCK g_mailboxLock = SRWLOCK_INIT;
bool g_hasReady = false;
std::vector<TextureOp> g_pendingOps;
size_t g_pendingOpBytes = 0;

std::atomic<bool> g_hasDraws{ false };
std::atomic<bool> g_hasPendingOps{ false };
std::atomic<int> g_drainSlots{ 0 };

OverlayRenderer g_renderer;

void StageUpload(TextureUploadData&& upload)
{
	TextureOp op;
	op.kind = TextureOpKind::Upload;
	op.id = upload.id;
	op.upload = std::move(upload);
	g_stageOps.push_back(std::move(op));
}

void StageSubUpload(TextureSubUpload&& sub)
{
	TextureOp op;
	op.kind = TextureOpKind::SubUpload;
	op.id = sub.id;
	op.subUpload = std::move(sub);
	g_stageOps.push_back(std::move(op));
}

void StageDelete(uint64_t id)
{
	TextureOp op;
	op.kind = TextureOpKind::Delete;
	op.id = id;
	g_stageOps.push_back(std::move(op));
}

// Coalesce superseded uploads for the same id and cap queued pixel bytes while occluded/minimized.
void AppendPendingOpsLocked(std::vector<TextureOp>& staged)
{
	for (TextureOp& op : staged)
	{
		if (op.kind == TextureOpKind::Upload || op.kind == TextureOpKind::Delete)
		{
			auto writeIt = g_pendingOps.begin();
			for (auto it = g_pendingOps.begin(); it != g_pendingOps.end(); ++it)
			{
				if (it->id == op.id && it->kind != TextureOpKind::Delete)
				{
					g_pendingOpBytes -= it->ByteCount();
					continue;
				}
				if (writeIt != it)
					*writeIt = std::move(*it);
				++writeIt;
			}
			g_pendingOps.erase(writeIt, g_pendingOps.end());
		}

		const size_t opBytes = op.ByteCount();
		if (opBytes > 0 && g_pendingOpBytes + opBytes > kMaxPendingOpBytes)
		{
			auto writeIt = g_pendingOps.begin();
			for (auto it = g_pendingOps.begin(); it != g_pendingOps.end(); ++it)
			{
				if (g_pendingOpBytes + opBytes > kMaxPendingOpBytes && it->kind != TextureOpKind::Delete)
				{
					g_pendingOpBytes -= it->ByteCount();
					continue;
				}
				if (writeIt != it)
					*writeIt = std::move(*it);
				++writeIt;
			}
			g_pendingOps.erase(writeIt, g_pendingOps.end());
		}

		if (opBytes > 0 && g_pendingOpBytes + opBytes > kMaxPendingOpBytes)
			continue;

		g_pendingOpBytes += opBytes;
		g_pendingOps.push_back(std::move(op));
	}

	staged.clear();
}

std::vector<uint8_t> ExpandAlpha8ToRgba8(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t srcRowBytes)
{
	std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4u);
	for (uint32_t y = 0; y < height; ++y)
	{
		const uint8_t* srcRow = pixels + static_cast<size_t>(y) * srcRowBytes;
		uint8_t* dstRow = rgba.data() + static_cast<size_t>(y) * width * 4u;
		for (uint32_t x = 0; x < width; ++x)
		{
			dstRow[x * 4u + 0u] = 255u;
			dstRow[x * 4u + 1u] = 255u;
			dstRow[x * 4u + 2u] = 255u;
			dstRow[x * 4u + 3u] = srcRow[x];
		}
	}
	return rgba;
}

OverlayBlend QuadBlendToOverlay(int blend)
{
	if (blend == QuadRenderer::Blend_Additive)
		return OverlayBlend::Additive;

	if (blend == QuadRenderer::Blend_Subtractive)
		return OverlayBlend::Subtractive;

	return OverlayBlend::Normal;
}

void EnsureObserver()
{
	if (g_observerInstalled)
		return;

	if (TextureLocks::AddObserver(&g_lockObserver))
		g_observerInstalled = true;
}

void ProcessDirtyTextures()
{
	g_lockObserver.Drain(g_dirtyScratch);

	for (const void* ptr : g_dirtyScratch)
	{
		const auto it = g_d3d9Textures.find(ptr);
		if (it != g_d3d9Textures.end())
			it->second.uploaded = false;
	}
}

void EvictIdleTextures()
{
	if (g_frame % kEvictCheckEvery != 0)
		return;

	for (auto it = g_d3d9Textures.begin(); it != g_d3d9Textures.end(); )
	{
		if (g_frame - it->second.lastFrame > kIdleEvictFrames)
		{
			StageDelete(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(it->first)));
			it = g_d3d9Textures.erase(it);
		}
		else
		{
			++it;
		}
	}
}

uint64_t EnsureD3D9Texture(IDirect3DTexture9* texture)
{
	if (texture == nullptr)
		return 0;

	const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(texture));
	const auto existing = g_d3d9Textures.find(texture);
	if (existing != g_d3d9Textures.end())
	{
		existing->second.lastFrame = g_frame;
		if (existing->second.uploaded)
			return id;
	}

	ID3D12Device* const device12 = D3D9On12::Device();
	if (device12 == nullptr)
		return 0;

	D3DSURFACE_DESC desc = {};
	if (FAILED(texture->GetLevelDesc(0, &desc)) || desc.Width == 0 || desc.Height == 0)
		return 0;

	const DXGI_FORMAT format = Batch2D::ToTextureFormat(desc.Format);
	if (format == DXGI_FORMAT_UNKNOWN)
		return 0;

	D3D12_RESOURCE_DESC texDesc = {};
	texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	texDesc.Width = desc.Width;
	texDesc.Height = desc.Height;
	texDesc.DepthOrArraySize = 1;
	texDesc.MipLevels = 1;
	texDesc.Format = format;
	texDesc.SampleDesc.Count = 1;

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
	UINT rows = 0;
	UINT64 rowBytes = 0;
	UINT64 total = 0;
	device12->GetCopyableFootprints(&texDesc, 0, 1, 0, &footprint, &rows, &rowBytes, &total);

	if (rows == 0 || rowBytes == 0 || total == UINT64_MAX)
		return 0;

	D3DLOCKED_RECT locked = {};
	if (FAILED(texture->LockRect(0, &locked, nullptr, D3DLOCK_READONLY)))
		return 0;

	if (locked.pBits == nullptr || locked.Pitch <= 0)
	{
		texture->UnlockRect(0);
		return 0;
	}

	TextureUploadData upload;
	try
	{
		upload.id = id;
		upload.width = desc.Width;
		upload.height = desc.Height;
		upload.format = format;
		upload.rowBytes = static_cast<uint32_t>(rowBytes);
		upload.rows = rows;
		upload.pixels.resize(static_cast<size_t>(rows) * upload.rowBytes);

		const size_t copyBytes = static_cast<size_t>(rowBytes < static_cast<UINT64>(locked.Pitch)
			? rowBytes : static_cast<UINT64>(locked.Pitch));

		for (UINT row = 0; row < rows; ++row)
		{
			std::memcpy(upload.pixels.data() + static_cast<size_t>(row) * upload.rowBytes,
				static_cast<const uint8_t*>(locked.pBits) + static_cast<size_t>(row) * locked.Pitch, copyBytes);
		}
	}
	catch (const std::bad_alloc&)
	{
		texture->UnlockRect(0);
		return 0;
	}

	texture->UnlockRect(0);

	try
	{
		StageUpload(std::move(upload));
		auto& entry = g_d3d9Textures[texture];
		entry.lastFrame = g_frame;
		entry.uploaded = true;
	}
	catch (const std::bad_alloc&)
	{
		return 0;
	}

	return id;
}

void UpdateImGuiTexture(ImTextureData* tex)
{
	if (tex == nullptr)
		return;

	const uint32_t bpp = tex->BytesPerPixel == 1 ? 1u : 4u;

	if (tex->Status == ImTextureStatus_WantCreate)
	{
		if (tex->Pixels == nullptr || tex->Width <= 0 || tex->Height <= 0)
			return;

		const uint32_t width = static_cast<uint32_t>(tex->Width);
		const uint32_t height = static_cast<uint32_t>(tex->Height);
		uint64_t id = 0;

		try
		{
			if (bpp == 1u)
			{
				const std::vector<uint8_t> rgba = ExpandAlpha8ToRgba8(
					static_cast<const uint8_t*>(tex->GetPixels()), width, height, width);
				id = CreateNativeTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), width * 4u);
			}
			else
			{
				id = CreateNativeTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM,
					static_cast<const uint8_t*>(tex->GetPixels()), width * 4u);
			}
		}
		catch (const std::bad_alloc&)
		{
			return;
		}

		if (id != 0)
		{
			tex->SetTexID(static_cast<ImTextureID>(id));
			tex->SetStatus(ImTextureStatus_OK);
		}
		return;
	}

	if (tex->Status == ImTextureStatus_WantUpdates)
	{
		if (tex->Pixels == nullptr || tex->Width <= 0 || tex->Height <= 0)
			return;

		const uint32_t width = static_cast<uint32_t>(tex->Width);
		const uint32_t height = static_cast<uint32_t>(tex->Height);

		if (!IsNativeTexture(static_cast<uint64_t>(tex->TexID)))
		{
			if (tex->TexID != ImTextureID_Invalid)
			{
				reinterpret_cast<IDirect3DTexture9*>(static_cast<uintptr_t>(tex->TexID))->Release();
				tex->SetTexID(ImTextureID_Invalid);
			}

			uint64_t id = 0;
			try
			{
				if (bpp == 1u)
				{
					const std::vector<uint8_t> rgba = ExpandAlpha8ToRgba8(
						static_cast<const uint8_t*>(tex->GetPixels()), width, height, width);
					id = CreateNativeTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), width * 4u);
				}
				else
				{
					id = CreateNativeTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM,
						static_cast<const uint8_t*>(tex->GetPixels()), width * 4u);
				}
			}
			catch (const std::bad_alloc&)
			{
				return;
			}

			if (id != 0)
			{
				tex->SetTexID(static_cast<ImTextureID>(id));
				tex->SetStatus(ImTextureStatus_OK);
			}
			return;
		}

		const uint32_t fullPitch = width * bpp;
		for (const ImTextureRect& rect : tex->Updates)
		{
			if (bpp == 1u)
			{
				try
				{
					const std::vector<uint8_t> rgba = ExpandAlpha8ToRgba8(
						static_cast<const uint8_t*>(tex->GetPixelsAt(rect.x, rect.y)),
						rect.w, rect.h, fullPitch);
					UpdateNativeTexture(static_cast<uint64_t>(tex->TexID), rect.x, rect.y, rect.w, rect.h,
						rgba.data(), static_cast<uint32_t>(rect.w) * 4u);
				}
				catch (const std::bad_alloc&)
				{
				}
			}
			else
			{
				UpdateNativeTexture(static_cast<uint64_t>(tex->TexID), rect.x, rect.y, rect.w, rect.h,
					static_cast<const uint8_t*>(tex->GetPixelsAt(rect.x, rect.y)), fullPitch);
			}
		}

		tex->SetStatus(ImTextureStatus_OK);
		return;
	}

	if (tex->Status == ImTextureStatus_WantDestroy)
	{
		if (tex->TexID != ImTextureID_Invalid)
		{
			const uint64_t id = static_cast<uint64_t>(tex->TexID);
			if (IsNativeTexture(id))
				ReleaseNativeTexture(id);
			else
				reinterpret_cast<IDirect3DTexture9*>(static_cast<uintptr_t>(id))->Release();

			tex->SetTexID(ImTextureID_Invalid);
		}

		tex->SetStatus(ImTextureStatus_Destroyed);
	}
}

void FlushStagedOpsToMailbox()
{
	if (g_stageOps.empty())
		return;

	ExclusiveSrwGuard guard(g_mailboxLock);
	AppendPendingOpsLocked(g_stageOps);
	g_hasPendingOps.store(!g_pendingOps.empty(), std::memory_order_release);
}

}

bool IsEnabled()
{
	return !g_rendererFailed.load(std::memory_order_acquire) &&
		D3D9On12::Device() != nullptr && OwnPresenter::WillPresent();
}

bool BeginFrame(IDirect3DDevice9* device, uint32_t width, uint32_t height)
{
	g_recording = false;

	if (device == nullptr || width == 0 || height == 0 || !IsEnabled())
	{
		return false;
	}

	EnsureObserver();
	++g_frame;
	ProcessDirtyTextures();
	EvictIdleTextures();

	g_write.Clear();
	g_write.width = width;
	g_write.height = height;
	g_recording = true;
	return true;
}

bool IsRecording()
{
	return g_recording;
}

void EndFrame()
{
	if (!g_recording)
		return;

	g_recording = false;

	const bool hasDraws = !g_write.draws.empty();

	ExclusiveSrwGuard guard(g_mailboxLock);
	g_ready.vertices.swap(g_write.vertices);
	g_ready.indices.swap(g_write.indices);
	g_ready.draws.swap(g_write.draws);
	g_ready.width = g_write.width;
	g_ready.height = g_write.height;
	g_hasReady = true;

	AppendPendingOpsLocked(g_stageOps);

	g_hasDraws.store(hasDraws, std::memory_order_release);
	g_hasPendingOps.store(!g_pendingOps.empty(), std::memory_order_release);
}

void AppendQuads(const OverlayVertex* vertices, uint32_t vertexCount, IDirect3DTexture9* texture, int blend)
{
	if (!g_recording || vertices == nullptr || vertexCount == 0 || g_write.width == 0 || g_write.height == 0)
		return;

	const uint64_t textureId = EnsureD3D9Texture(texture);
	const int32_t firstVertex = static_cast<int32_t>(g_write.vertices.size());
	g_write.vertices.insert(g_write.vertices.end(), vertices, vertices + vertexCount);

	OverlayDraw draw = {};
	draw.textureId = textureId;
	draw.baseVertex = firstVertex;
	draw.firstIndex = 0;
	draw.count = vertexCount;
	draw.blend = QuadBlendToOverlay(blend);
	draw.indexed = false;
	draw.hasScissor = false;

	// QuadRenderer subtracts 0.5 for D3D9 pixel centres; shifting the ortho bounds by -0.5 aligns D3D12 pixel edges.
	MakeOrtho(-0.5f, static_cast<float>(g_write.width) - 0.5f, -0.5f,
		static_cast<float>(g_write.height) - 0.5f, draw.transform);

	g_write.draws.push_back(draw);
}

void AppendRmlDraw(const OverlayVertex* vertices, uint32_t vertexCount, const uint32_t* indices, uint32_t indexCount,
	uint64_t textureId, const float mvp[16], bool hasScissor, const D3D12_RECT& scissor)
{
	if (!g_recording || vertices == nullptr || vertexCount == 0 || indices == nullptr || indexCount == 0 ||
		mvp == nullptr)
	{
		return;
	}

	D3D12_RECT clampedScissor = {};
	if (hasScissor)
	{
		clampedScissor = ClampScissor(static_cast<float>(scissor.left), static_cast<float>(scissor.top),
			static_cast<float>(scissor.right), static_cast<float>(scissor.bottom), g_write.width, g_write.height);
		if (clampedScissor.right <= clampedScissor.left || clampedScissor.bottom <= clampedScissor.top)
			return;
	}

	const int32_t baseVertex = static_cast<int32_t>(g_write.vertices.size());
	const uint32_t firstIndex = static_cast<uint32_t>(g_write.indices.size());

	g_write.vertices.insert(g_write.vertices.end(), vertices, vertices + vertexCount);
	g_write.indices.insert(g_write.indices.end(), indices, indices + indexCount);

	OverlayDraw draw = {};
	draw.textureId = textureId;
	draw.baseVertex = baseVertex;
	draw.firstIndex = firstIndex;
	draw.count = indexCount;
	draw.scissor = clampedScissor;
	std::memcpy(draw.transform, mvp, sizeof(draw.transform));
	draw.blend = OverlayBlend::Premultiplied;
	draw.indexed = true;
	draw.hasScissor = hasScissor;

	g_write.draws.push_back(draw);
}

void RecordImGui(ImDrawData* drawData)
{
	if (!g_recording || drawData == nullptr || drawData->DisplaySize.x <= 0.0f || drawData->DisplaySize.y <= 0.0f)
		return;

	if (drawData->Textures != nullptr)
	{
		for (ImTextureData* tex : *drawData->Textures)
		{
			if (tex->Status != ImTextureStatus_OK)
				UpdateImGuiTexture(tex);
		}
	}

	if (drawData->TotalVtxCount == 0 || drawData->TotalIdxCount == 0)
		return;

	float ortho[16] = {};
	const float left = drawData->DisplayPos.x;
	const float right = drawData->DisplayPos.x + drawData->DisplaySize.x;
	const float top = drawData->DisplayPos.y;
	const float bottom = drawData->DisplayPos.y + drawData->DisplaySize.y;
	MakeOrtho(left, right, top, bottom, ortho);

	const ImVec2 clipOff = drawData->DisplayPos;

	for (const ImDrawList* drawList : drawData->CmdLists)
	{
		const int32_t listVertexBase = static_cast<int32_t>(g_write.vertices.size());
		const uint32_t listIndexBase = static_cast<uint32_t>(g_write.indices.size());

		g_write.vertices.reserve(g_write.vertices.size() + static_cast<size_t>(drawList->VtxBuffer.Size));
		for (int i = 0; i < drawList->VtxBuffer.Size; ++i)
		{
			const ImDrawVert& src = drawList->VtxBuffer.Data[i];
			g_write.vertices.push_back({ src.pos.x, src.pos.y, src.uv.x, src.uv.y, RgbaToBgra(src.col) });
		}

		g_write.indices.reserve(g_write.indices.size() + static_cast<size_t>(drawList->IdxBuffer.Size));
		for (int i = 0; i < drawList->IdxBuffer.Size; ++i)
			g_write.indices.push_back(static_cast<uint32_t>(drawList->IdxBuffer.Data[i]));

		for (int cmdIndex = 0; cmdIndex < drawList->CmdBuffer.Size; ++cmdIndex)
		{
			const ImDrawCmd& cmd = drawList->CmdBuffer[cmdIndex];
			if (cmd.UserCallback != nullptr || cmd.ElemCount == 0)
				continue;

			const D3D12_RECT scissor = ClampScissor(cmd.ClipRect.x - clipOff.x, cmd.ClipRect.y - clipOff.y,
				cmd.ClipRect.z - clipOff.x, cmd.ClipRect.w - clipOff.y, g_write.width, g_write.height);

			if (scissor.right <= scissor.left || scissor.bottom <= scissor.top)
				continue;

			const uint64_t rawId = static_cast<uint64_t>(cmd.GetTexID());
			uint64_t texId = 0;

			if (rawId != 0)
			{
				texId = IsNativeTexture(rawId) ? rawId
					: EnsureD3D9Texture(reinterpret_cast<IDirect3DTexture9*>(static_cast<uintptr_t>(rawId)));
			}

			OverlayDraw draw = {};
			draw.textureId = texId;
			draw.baseVertex = listVertexBase + static_cast<int32_t>(cmd.VtxOffset);
			draw.firstIndex = listIndexBase + cmd.IdxOffset;
			draw.count = cmd.ElemCount;
			draw.scissor = scissor;
			std::memcpy(draw.transform, ortho, sizeof(draw.transform));
			draw.blend = OverlayBlend::ImGui;
			draw.indexed = true;
			draw.hasScissor = true;

			g_write.draws.push_back(draw);
		}
	}
}

uint64_t CreateNativeTexture(uint32_t width, uint32_t height, DXGI_FORMAT format, const uint8_t* pixels,
	uint32_t rowBytes)
{
	if (width == 0 || height == 0 || pixels == nullptr || rowBytes == 0 || format == DXGI_FORMAT_UNKNOWN)
		return 0;

	const uint64_t id = (static_cast<uint64_t>(g_nextNativeIndex++) << 1) | 1u;

	try
	{
		TextureUploadData upload;
		upload.id = id;
		upload.width = width;
		upload.height = height;
		upload.format = format;
		upload.rowBytes = rowBytes;
		upload.rows = height;
		upload.pixels.assign(pixels, pixels + static_cast<size_t>(height) * rowBytes);

		StageUpload(std::move(upload));
		if (!g_recording)
			FlushStagedOpsToMailbox();
	}
	catch (const std::bad_alloc&)
	{
		return 0;
	}

	return id;
}

void UpdateNativeTexture(uint64_t id, uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t* pixels,
	uint32_t srcRowBytes)
{
	if (!IsNativeTexture(id) || width == 0 || height == 0 || pixels == nullptr || srcRowBytes == 0)
		return;

	const uint32_t dstRowBytes = width * 4u;
	if (srcRowBytes < dstRowBytes)
		return;

	try
	{
		TextureSubUpload sub;
		sub.id = id;
		sub.x = x;
		sub.y = y;
		sub.width = width;
		sub.height = height;
		sub.rowBytes = dstRowBytes;
		sub.pixels.resize(static_cast<size_t>(height) * dstRowBytes);

		for (uint32_t row = 0; row < height; ++row)
		{
			std::memcpy(sub.pixels.data() + static_cast<size_t>(row) * dstRowBytes,
				pixels + static_cast<size_t>(row) * srcRowBytes, dstRowBytes);
		}

		StageSubUpload(std::move(sub));
		if (!g_recording)
			FlushStagedOpsToMailbox();
	}
	catch (const std::bad_alloc&)
	{
	}
}

void ReleaseNativeTexture(uint64_t id)
{
	if (!IsNativeTexture(id))
		return;

	try
	{
		StageDelete(id);
		if (!g_recording)
			FlushStagedOpsToMailbox();
	}
	catch (const std::bad_alloc&)
	{
	}
}

void OnTextureBuried(IDirect3DTexture9* texture)
{
	if (texture == nullptr)
		return;

	const auto it = g_d3d9Textures.find(texture);
	if (it == g_d3d9Textures.end())
		return;

	g_d3d9Textures.erase(it);

	try
	{
		StageDelete(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(texture)));
		if (!g_recording)
			FlushStagedOpsToMailbox();
	}
	catch (const std::bad_alloc&)
	{
	}
}

void InvalidateImGuiTextures()
{
	if (ImGui::GetCurrentContext() == nullptr)
		return;

	for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
	{
		if (tex != nullptr && tex->TexID != ImTextureID_Invalid &&
			IsNativeTexture(static_cast<uint64_t>(tex->TexID)))
		{
			ReleaseNativeTexture(static_cast<uint64_t>(tex->TexID));
			tex->SetTexID(ImTextureID_Invalid);
			tex->SetStatus(ImTextureStatus_Destroyed);
		}
	}
}

void OnDeviceLost()
{
	g_recording = false;
	g_d3d9Textures.clear();
	g_lockObserver.Clear();
	g_stageOps.clear();
	g_write.Clear();

	ExclusiveSrwGuard guard(g_mailboxLock);
	g_ready.Clear();
	g_hasReady = false;
	g_pendingOps.clear();
	g_pendingOpBytes = 0;
	g_hasDraws.store(false, std::memory_order_release);
	g_hasPendingOps.store(false, std::memory_order_release);
}

bool HasContent()
{
	return !g_rendererFailed.load(std::memory_order_acquire) &&
		(g_hasDraws.load(std::memory_order_acquire) ||
			g_hasPendingOps.load(std::memory_order_acquire) ||
			g_drainSlots.load(std::memory_order_acquire) > 0);
}

void Composite(ID3D12GraphicsCommandList* list, ID3D12Resource* target, int ringSlot)
{
	if (list == nullptr || target == nullptr || g_rendererFailed.load(std::memory_order_acquire))
		return;

	if (!g_renderer.IsCreated())
	{
		char status[kStatusSize] = {};
		if (!g_renderer.Create(D3D9On12::Device(), status, sizeof(status)))
		{
			LOG_WARN("[Overlay12] could not start D3D12 overlay renderer: %s", status);
			g_rendererFailed.store(true, std::memory_order_release);
			return;
		}

		LOG("[Overlay12] D3D12 overlay compositor started");
	}

	g_renderer.BeginSlot(ringSlot);

	std::vector<TextureOp> ops;
	{
		ExclusiveSrwGuard guard(g_mailboxLock);
		if (g_hasReady)
		{
			g_read.vertices.swap(g_ready.vertices);
			g_read.indices.swap(g_ready.indices);
			g_read.draws.swap(g_ready.draws);
			g_read.width = g_ready.width;
			g_read.height = g_ready.height;
			g_hasReady = false;
		}
		ops.swap(g_pendingOps);
		g_pendingOpBytes = 0;
		g_hasPendingOps.store(false, std::memory_order_release);
	}

	bool retiredAny = false;
	for (const TextureOp& op : ops)
	{
		if (op.kind == TextureOpKind::Delete)
		{
			g_renderer.RetireTexture(ringSlot, op.id);
			retiredAny = true;
		}
		else if (op.kind == TextureOpKind::Upload)
		{
			g_renderer.UploadTexture(list, ringSlot, op.upload);
			retiredAny = true;
		}
		else if (op.kind == TextureOpKind::SubUpload)
		{
			g_renderer.UpdateTextureRect(list, ringSlot, op.subUpload);
			retiredAny = true;
		}
	}

	if (retiredAny)
	{
		g_drainSlots.store(OverlayRenderer::kMemorySets, std::memory_order_release);
	}
	else
	{
		int remaining = g_drainSlots.load(std::memory_order_acquire);
		if (remaining > 0)
			g_drainSlots.store(remaining - 1, std::memory_order_release);
	}

	if (!g_read.draws.empty())
		g_renderer.Record(list, target, ringSlot, g_read);
}

void ReleaseRenderResources()
{
	g_renderer.Release();
	g_read.Clear();
	g_drainSlots.store(0, std::memory_order_release);
}

}
