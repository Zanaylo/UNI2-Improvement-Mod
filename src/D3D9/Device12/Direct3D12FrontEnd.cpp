#include "D3D9/Device12/Direct3D12FrontEnd.h"

#include "Core/ComRef.h"
#include "D3D9/Device/TextureLocks.h"
#include "D3D9/Device12/BufferContent.h"
#include "D3D9/Device12/WindowPlacement.h"

#include <d3d12.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

namespace Device12 {

namespace {

volatile uint32_t g_hookAnchor = 0;

struct VTableSpan
{
	void* const* entries;
	size_t count;
};

SRWLOCK g_vtableLock = SRWLOCK_INIT;
std::vector<VTableSpan> g_vtables;

void RegisterVTable(const void* object, size_t count)
{
	if (object == nullptr || count == 0)
		return;

	void* const* const entries = *reinterpret_cast<void* const* const*>(object);
	if (entries == nullptr)
		return;

	AcquireSRWLockExclusive(&g_vtableLock);
	for (const VTableSpan& existing : g_vtables)
	{
		if (existing.entries == entries)
		{
			ReleaseSRWLockExclusive(&g_vtableLock);
			return;
		}
	}
	g_vtables.push_back({ entries, count });
	ReleaseSRWLockExclusive(&g_vtableLock);
}

constexpr UINT kMaxRenderStates = 256;
constexpr UINT kMaxSamplers = 16;
constexpr UINT kMaxSamplerStates = 16;
constexpr UINT kMaxTextureStages = 8;
constexpr UINT kMaxTssStates = 34;
constexpr UINT kMaxStreams = 16;
constexpr UINT kMaxRts = 4;
constexpr UINT kMaxVsConstF = 256;
constexpr UINT kMaxPsConstF = 224;
constexpr UINT kMaxConstI = 16;
constexpr UINT kMaxConstB = 16;

constexpr D3DFORMAT kDxt1 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '1'));
constexpr D3DFORMAT kDxt2 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '2'));
constexpr D3DFORMAT kDxt3 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '3'));
constexpr D3DFORMAT kDxt4 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '4'));
constexpr D3DFORMAT kDxt5 = static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', 'T', '5'));

void CopyShaderTokens(const DWORD* tokens, std::vector<DWORD>& out)
{
	if (tokens == nullptr)
		return;

	const DWORD* cur = tokens;
	while (*cur != 0x0000FFFFu)
	{
		const DWORD token = *cur++;
		out.push_back(token);
		if ((token & 0xFFFFu) == 0xFFFEu)
		{
			const UINT payload = (token >> 16) & 0x7FFFu;
			for (UINT i = 0; i < payload; ++i)
				out.push_back(*cur++);
		}
	}
	out.push_back(0x0000FFFFu);
}

void SurfaceMetrics(D3DFORMAT format, UINT width, UINT height, UINT& outPitch, UINT& outRows, UINT& outBytesPerUnit,
	UINT& outBlockDim)
{
	const UINT safeW = width > 0 ? width : 1u;
	const UINT safeH = height > 0 ? height : 1u;

	if (format == kDxt1)
	{
		const UINT bw = safeW > 3 ? (safeW + 3) / 4 : 1;
		const UINT bh = safeH > 3 ? (safeH + 3) / 4 : 1;
		outBytesPerUnit = 8;
		outBlockDim = 4;
		outPitch = bw * 8;
		outRows = bh;
		return;
	}

	if (format == kDxt2 || format == kDxt3 || format == kDxt4 || format == kDxt5)
	{
		const UINT bw = safeW > 3 ? (safeW + 3) / 4 : 1;
		const UINT bh = safeH > 3 ? (safeH + 3) / 4 : 1;
		outBytesPerUnit = 16;
		outBlockDim = 4;
		outPitch = bw * 16;
		outRows = bh;
		return;
	}

	UINT bpp = 4;
	switch (format)
	{
	case D3DFMT_A8:
	case D3DFMT_L8:
	case D3DFMT_P8:
		bpp = 1;
		break;
	case D3DFMT_R5G6B5:
	case D3DFMT_X1R5G5B5:
	case D3DFMT_A1R5G5B5:
	case D3DFMT_A4R4G4B4:
	case D3DFMT_X4R4G4B4:
	case D3DFMT_A8L8:
	case D3DFMT_L16:
	case D3DFMT_V8U8:
	case D3DFMT_YUY2:
	case D3DFMT_UYVY:
	case D3DFMT_D16:
	case D3DFMT_R16F:
		bpp = 2;
		break;
	case D3DFMT_R8G8B8:
		bpp = 3;
		break;
	case D3DFMT_A16B16G16R16:
	case D3DFMT_A16B16G16R16F:
	case D3DFMT_G32R32F:
		bpp = 8;
		break;
	case D3DFMT_A32B32G32R32F:
		bpp = 16;
		break;
	default:
		bpp = 4;
		break;
	}

	outBytesPerUnit = bpp;
	outBlockDim = 1;
	outPitch = safeW * bpp;
	outRows = safeH;
}

D3DMATRIX IdentityMatrix()
{
	D3DMATRIX m = {};
	m._11 = 1.0f;
	m._22 = 1.0f;
	m._33 = 1.0f;
	m._44 = 1.0f;
	return m;
}

class PrivateDataStore
{
public:
	~PrivateDataStore()
	{
		Clear();
	}

	HRESULT Set(REFGUID guid, const void* data, DWORD size, DWORD flags)
	{
		Free(guid);
		if (data == nullptr)
			return D3DERR_INVALIDCALL;

		try
		{
			Entry entry;
			entry.guid = guid;
			entry.isUnknown = (flags & D3DSPD_IUNKNOWN) != 0;
			if (entry.isUnknown)
			{
				entry.unknown = const_cast<IUnknown*>(static_cast<const IUnknown*>(data));
				entry.unknown->AddRef();
			}
			else
			{
				const auto* bytes = static_cast<const uint8_t*>(data);
				entry.bytes.assign(bytes, bytes + size);
			}

			m_entries.push_back(std::move(entry));
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			return E_OUTOFMEMORY;
		}
	}

	HRESULT Get(REFGUID guid, void* data, DWORD* size) const
	{
		if (size == nullptr)
			return D3DERR_INVALIDCALL;

		for (const Entry& entry : m_entries)
		{
			if (std::memcmp(&entry.guid, &guid, sizeof(GUID)) != 0)
				continue;

			if (entry.isUnknown)
			{
				if (*size < sizeof(IUnknown*))
				{
					*size = sizeof(IUnknown*);
					return D3DERR_MOREDATA;
				}
				if (data != nullptr)
				{
					entry.unknown->AddRef();
					*static_cast<IUnknown**>(data) = entry.unknown;
				}
				*size = sizeof(IUnknown*);
				return D3D_OK;
			}

			const DWORD needed = static_cast<DWORD>(entry.bytes.size());
			if (*size < needed)
			{
				*size = needed;
				return D3DERR_MOREDATA;
			}

			if (data != nullptr && needed > 0)
				std::memcpy(data, entry.bytes.data(), needed);

			*size = needed;
			return D3D_OK;
		}

		return D3DERR_NOTFOUND;
	}

	HRESULT Free(REFGUID guid)
	{
		for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
		{
			if (std::memcmp(&it->guid, &guid, sizeof(GUID)) != 0)
				continue;

			if (it->isUnknown && it->unknown != nullptr)
				it->unknown->Release();

			m_entries.erase(it);
			return D3D_OK;
		}
		return D3D_OK;
	}

	void Clear()
	{
		for (Entry& entry : m_entries)
		{
			if (entry.isUnknown && entry.unknown != nullptr)
				entry.unknown->Release();
		}
		m_entries.clear();
	}

private:
	struct Entry
	{
		GUID guid = {};
		bool isUnknown = false;
		IUnknown* unknown = nullptr;
		std::vector<uint8_t> bytes;
	};

	std::vector<Entry> m_entries;
};

class FrontEndD3D9;
class FrontEndDevice9;
class FrontEndTexture9;

void NotifyParentTextureWrite(FrontEndTexture9* texture, DWORD flags);

class FrontEndSurface9 final : public IDirect3DSurface9
{
public:
	FrontEndSurface9(FrontEndDevice9* device, IUnknown* container, const D3DSURFACE_DESC& desc)
		: m_device(device), m_container(container), m_desc(desc)
	{
		static std::once_flag once;
		std::call_once(once, [this]() { RegisterVTable(this, 17); });
		InitializeCriticalSection(&m_pixelLock);
		SurfaceMetrics(desc.Format, desc.Width, desc.Height, m_pitch, m_rows, m_unitBytes, m_blockDim);
	}

	~FrontEndSurface9()
	{
		DeleteCriticalSection(&m_pixelLock);
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr)
			return E_POINTER;

		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(IDirect3DSurface9))
		{
			*ppv = static_cast<IDirect3DSurface9*>(this);
			AddRef();
			return S_OK;
		}

		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }

	__declspec(noinline) ULONG STDMETHODCALLTYPE Release() override
	{
		g_hookAnchor = 0x1010;
		const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&m_refs));
		if (refs == 0)
			delete this;
		return refs;
	}

	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, CONST void* pData, DWORD SizeOfData, DWORD Flags) override
	{
		return m_private.Set(refguid, pData, SizeOfData, Flags);
	}
	HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override
	{
		return m_private.Get(refguid, pData, pSizeOfData);
	}
	HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override { return m_private.Free(refguid); }
	DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override { const DWORD old = m_priority; m_priority = PriorityNew; return old; }
	DWORD STDMETHODCALLTYPE GetPriority() override { return m_priority; }
	void STDMETHODCALLTYPE PreLoad() override {}
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_SURFACE; }

	HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void** ppContainer) override
	{
		if (m_container == nullptr)
			return E_NOINTERFACE;
		return m_container->QueryInterface(riid, ppContainer);
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC* pDesc) override
	{
		g_hookAnchor = 0x1011;
		if (pDesc == nullptr)
			return D3DERR_INVALIDCALL;
		*pDesc = m_desc;
		return D3D_OK;
	}

	HRESULT LockPixels(D3DLOCKED_RECT* pLockedRect, CONST RECT* pRect, DWORD flags)
	{
		if (pLockedRect == nullptr)
			return D3DERR_INVALIDCALL;

		if (pRect != nullptr && (pRect->left < 0 || pRect->top < 0 ||
			static_cast<UINT>(pRect->left) >= m_desc.Width || static_cast<UINT>(pRect->top) >= m_desc.Height))
		{
			return D3DERR_INVALIDCALL;
		}

		EnterCriticalSection(&m_pixelLock);
		if (!EnsurePixelsLocked())
		{
			LeaveCriticalSection(&m_pixelLock);
			return E_OUTOFMEMORY;
		}

		if ((flags & D3DLOCK_READONLY) == 0)
			m_hasPixels.store(true, std::memory_order_release);

		pLockedRect->Pitch = static_cast<INT>(m_pitch);
		if (pRect != nullptr)
		{
			const UINT bx = static_cast<UINT>(pRect->left) / m_blockDim;
			const UINT by = static_cast<UINT>(pRect->top) / m_blockDim;
			const size_t offset = static_cast<size_t>(by) * m_pitch + static_cast<size_t>(bx) * m_unitBytes;
			if (offset >= m_pixels.size())
			{
				LeaveCriticalSection(&m_pixelLock);
				return D3DERR_INVALIDCALL;
			}
			pLockedRect->pBits = m_pixels.data() + offset;
		}
		else
		{
			pLockedRect->pBits = m_pixels.data();
		}
		return D3D_OK;
	}

	void UnlockPixels()
	{
		LeaveCriticalSection(&m_pixelLock);
	}

	// DirectShow video playback (CDxDShowMovie) and D3DXLoadSurfaceFromMemory write texture mip 0 via surface LockRect.
	HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT* pLockedRect, CONST RECT* pRect, DWORD Flags) override
	{
		const HRESULT result = LockPixels(pLockedRect, pRect, Flags);
		if (SUCCEEDED(result) && (Flags & D3DLOCK_READONLY) == 0)
		{
			FrontEndTexture9* const parent = m_parentTexture.load(std::memory_order_acquire);
			if (parent != nullptr)
			{
				m_lockedForWrite.store(true, std::memory_order_release);
				NotifyParentTextureWrite(parent, Flags);
			}
		}
		return result;
	}

	HRESULT STDMETHODCALLTYPE UnlockRect() override
	{
		const bool notify = m_lockedForWrite.exchange(false, std::memory_order_acq_rel);
		FrontEndTexture9* const parent = notify ? m_parentTexture.load(std::memory_order_acquire) : nullptr;
		UnlockPixels();
		if (parent != nullptr)
			NotifyParentTextureWrite(parent, 0);
		return D3D_OK;
	}
	HRESULT STDMETHODCALLTYPE GetDC(HDC* phdc) override { if (phdc) *phdc = nullptr; return D3DERR_INVALIDCALL; }
	HRESULT STDMETHODCALLTYPE ReleaseDC(HDC) override { return D3D_OK; }

	bool EnsurePixelsLocked()
	{
		const uint64_t needed64 = static_cast<uint64_t>(m_pitch) * m_rows;
		if (needed64 > (std::numeric_limits<size_t>::max)())
			return false;
		const size_t needed = needed64 > 0 ? static_cast<size_t>(needed64) : 4u;
		if (m_pixels.size() < needed)
		{
			try
			{
				m_pixels.resize(needed, 0);
			}
			catch (const std::bad_alloc&)
			{
				return false;
			}
		}
		return true;
	}

	void LockAccess() { EnterCriticalSection(&m_pixelLock); }
	void UnlockAccess() { LeaveCriticalSection(&m_pixelLock); }
	uint8_t* PixelsLocked() { return m_pixels.data(); }
	size_t PixelBytesLocked() const { return m_pixels.size(); }
	void MarkWritten() { m_hasPixels.store(true, std::memory_order_release); }
	bool HasPixels() const { return m_hasPixels.load(std::memory_order_acquire); }
	UINT Pitch() const { return m_pitch; }
	UINT Rows() const { return m_rows; }
	UINT UnitBytes() const { return m_unitBytes; }
	UINT BlockDim() const { return m_blockDim; }
	const D3DSURFACE_DESC& Desc() const { return m_desc; }
	FrontEndTexture9* ParentTexture() const { return m_parentTexture.load(std::memory_order_acquire); }
	void SetParentTexture(FrontEndTexture9* tex) { m_parentTexture.store(tex, std::memory_order_release); }
	void ClearParent()
	{
		m_parentTexture.store(nullptr, std::memory_order_release);
		m_container = nullptr;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	IUnknown* m_container = nullptr;
	std::atomic<FrontEndTexture9*> m_parentTexture{ nullptr };
	D3DSURFACE_DESC m_desc = {};
	DWORD m_priority = 0;
	PrivateDataStore m_private;
	CRITICAL_SECTION m_pixelLock = {};
	UINT m_pitch = 0;
	UINT m_rows = 0;
	UINT m_unitBytes = 4;
	UINT m_blockDim = 1;
	std::atomic<bool> m_hasPixels{ false };
	std::atomic<bool> m_lockedForWrite{ false };
	std::vector<uint8_t> m_pixels;
};

class FrontEndTexture9 final : public IDirect3DTexture9
{
public:
	FrontEndTexture9(FrontEndDevice9* device, UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool)
		: m_device(device), m_usage(usage), m_format(format), m_pool(pool)
	{
		static std::once_flag once;
		std::call_once(once, [this]() { RegisterVTable(this, 22); });
		UINT actualLevels = levels;
		if (actualLevels == 0)
		{
			if ((usage & D3DUSAGE_RENDERTARGET) != 0 && (usage & D3DUSAGE_AUTOGENMIPMAP) == 0)
			{
				actualLevels = 1;
			}
			else
			{
				actualLevels = 1;
				UINT dim = width > height ? width : height;
				while (dim > 1)
				{
					dim >>= 1;
					++actualLevels;
				}
			}
		}

		m_surfaces.reserve(actualLevels);
		UINT w = width > 0 ? width : 1;
		UINT h = height > 0 ? height : 1;
		for (UINT i = 0; i < actualLevels; ++i)
		{
			D3DSURFACE_DESC desc = {};
			desc.Format = format;
			desc.Type = D3DRTYPE_SURFACE;
			desc.Usage = usage;
			desc.Pool = pool;
			desc.MultiSampleType = D3DMULTISAMPLE_NONE;
			desc.MultiSampleQuality = 0;
			desc.Width = w;
			desc.Height = h;

			auto* surface = new FrontEndSurface9(device, static_cast<IDirect3DTexture9*>(this), desc);
			surface->SetParentTexture(this);
			ComRef<FrontEndSurface9> ref;
			*ref.Out() = surface;
			m_surfaces.push_back(std::move(ref));

			w = w > 1 ? w >> 1 : 1;
			h = h > 1 ? h >> 1 : 1;
		}
	}

	~FrontEndTexture9()
	{
		for (ComRef<FrontEndSurface9>& surface : m_surfaces)
		{
			if (surface)
				surface->ClearParent();
		}
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr)
			return E_POINTER;

		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) ||
			riid == __uuidof(IDirect3DBaseTexture9) || riid == __uuidof(IDirect3DTexture9))
		{
			*ppv = static_cast<IDirect3DTexture9*>(this);
			AddRef();
			return S_OK;
		}

		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }

	__declspec(noinline) ULONG STDMETHODCALLTYPE Release() override
	{
		g_hookAnchor = 0x1012;
		const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&m_refs));
		if (refs == 0)
			delete this;
		return refs;
	}

	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, CONST void* pData, DWORD SizeOfData, DWORD Flags) override
	{
		return m_private.Set(refguid, pData, SizeOfData, Flags);
	}
	HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override
	{
		return m_private.Get(refguid, pData, pSizeOfData);
	}
	HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override { return m_private.Free(refguid); }
	DWORD STDMETHODCALLTYPE SetPriority(DWORD PriorityNew) override { const DWORD old = m_priority; m_priority = PriorityNew; return old; }
	DWORD STDMETHODCALLTYPE GetPriority() override { return m_priority; }
	void STDMETHODCALLTYPE PreLoad() override {}
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_TEXTURE; }

	DWORD STDMETHODCALLTYPE SetLOD(DWORD LODNew) override { const DWORD old = m_lod; m_lod = LODNew; return old; }
	DWORD STDMETHODCALLTYPE GetLOD() override { return m_lod; }
	DWORD STDMETHODCALLTYPE GetLevelCount() override { return static_cast<DWORD>(m_surfaces.size()); }
	HRESULT STDMETHODCALLTYPE SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) override { m_filter = FilterType; return D3D_OK; }
	D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE GetAutoGenFilterType() override { return m_filter; }
	void STDMETHODCALLTYPE GenerateMipSubLevels() override {}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT Level, D3DSURFACE_DESC* pDesc) override
	{
		g_hookAnchor = 0x1013;
		if (Level >= m_surfaces.size() || pDesc == nullptr)
			return D3DERR_INVALIDCALL;
		return m_surfaces[Level]->GetDesc(pDesc);
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT Level, IDirect3DSurface9** ppSurfaceLevel) override
	{
		g_hookAnchor = 0x1014;
		if (Level >= m_surfaces.size() || ppSurfaceLevel == nullptr)
			return D3DERR_INVALIDCALL;
		m_surfaces[Level]->AddRef();
		*ppSurfaceLevel = m_surfaces[Level].Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE LockRect(UINT Level, D3DLOCKED_RECT* pLockedRect, CONST RECT* pRect, DWORD Flags) override
	{
		g_hookAnchor = 0x1001;
		if (Level >= m_surfaces.size())
			return D3DERR_INVALIDCALL;
		const HRESULT result = m_surfaces[Level]->LockPixels(pLockedRect, pRect, Flags);
		if (SUCCEEDED(result) && (Flags & D3DLOCK_READONLY) == 0)
			m_writeLocked.store(true, std::memory_order_release);
		return result;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE UnlockRect(UINT Level) override
	{
		g_hookAnchor = 0x1002;
		if (Level >= m_surfaces.size())
			return D3DERR_INVALIDCALL;
		m_surfaces[Level]->UnlockPixels();
		if (m_writeLocked.exchange(false, std::memory_order_acq_rel))
			NotifyParentTextureWrite(this, 0);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE AddDirtyRect(CONST RECT*) override { return D3D_OK; }

	FrontEndSurface9* LevelSurface(UINT level) const
	{
		return level < m_surfaces.size() ? m_surfaces[level].Get() : nullptr;
	}

	UINT PopulatedMipLevels() const
	{
		UINT highest = 1;
		for (size_t i = 1; i < m_surfaces.size(); ++i)
		{
			if (m_surfaces[i] && m_surfaces[i]->HasPixels())
				highest = static_cast<UINT>(i + 1);
		}
		return highest;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	DWORD m_usage = 0;
	D3DFORMAT m_format = D3DFMT_UNKNOWN;
	D3DPOOL m_pool = D3DPOOL_DEFAULT;
	DWORD m_priority = 0;
	DWORD m_lod = 0;
	D3DTEXTUREFILTERTYPE m_filter = D3DTEXF_LINEAR;
	PrivateDataStore m_private;
	std::atomic<bool> m_writeLocked{ false };
	std::vector<ComRef<FrontEndSurface9>> m_surfaces;
};

void NotifyParentTextureWrite(FrontEndTexture9* texture, DWORD flags)
{
	if (texture != nullptr)
		TextureLocks::NotifyWrite(static_cast<IDirect3DTexture9*>(texture), flags);
}

class FrontEndVertexBuffer9 final : public IDirect3DVertexBuffer9, public IBufferContent
{
public:
	FrontEndVertexBuffer9(FrontEndDevice9* device, UINT length, DWORD usage, DWORD fvf, D3DPOOL pool)
		: m_device(device)
	{
		m_desc.Format = D3DFMT_VERTEXDATA;
		m_desc.Type = D3DRTYPE_VERTEXBUFFER;
		m_desc.Usage = usage;
		m_desc.Pool = pool;
		m_desc.Size = length;
		m_desc.FVF = fvf;
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr)
			return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(IDirect3DVertexBuffer9))
		{
			*ppv = static_cast<IDirect3DVertexBuffer9*>(this);
			AddRef();
			return S_OK;
		}
		if (riid == __uuidof(IBufferContent))
		{
			*ppv = static_cast<IBufferContent*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, CONST void* pData, DWORD SizeOfData, DWORD Flags) override { return m_private.Set(refguid, pData, SizeOfData, Flags); }
	HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override { return m_private.Get(refguid, pData, pSizeOfData); }
	HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override { return m_private.Free(refguid); }
	DWORD STDMETHODCALLTYPE SetPriority(DWORD p) override { const DWORD o = m_priority; m_priority = p; return o; }
	DWORD STDMETHODCALLTYPE GetPriority() override { return m_priority; }
	void STDMETHODCALLTYPE PreLoad() override {}
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }

	HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) override
	{
		if (ppbData == nullptr)
			return D3DERR_INVALIDCALL;
		const size_t total = m_desc.Size > 0 ? m_desc.Size : 4u;
		if (OffsetToLock > total || (SizeToLock > 0 && SizeToLock > total - OffsetToLock))
			return D3DERR_INVALIDCALL;
		if (m_data.size() < total)
		{
			try
			{
				m_data.resize(total, 0);
			}
			catch (const std::bad_alloc&)
			{
				return E_OUTOFMEMORY;
			}
		}
		*ppbData = OffsetToLock < m_data.size() ? m_data.data() + OffsetToLock : m_data.data();
		if ((Flags & D3DLOCK_READONLY) == 0)
			m_writeCount.fetch_add(1, std::memory_order_relaxed);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE Unlock() override { return D3D_OK; }
	uint32_t STDMETHODCALLTYPE WriteCount() override { return m_writeCount.load(std::memory_order_relaxed); }
	const uint8_t* STDMETHODCALLTYPE Bytes() override { return m_data.data(); }
	UINT STDMETHODCALLTYPE ByteCount() override { return static_cast<UINT>(m_data.size()); }
	HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC* pDesc) override
	{
		if (pDesc == nullptr) return D3DERR_INVALIDCALL;
		*pDesc = m_desc;
		return D3D_OK;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	D3DVERTEXBUFFER_DESC m_desc = {};
	DWORD m_priority = 0;
	PrivateDataStore m_private;
	std::vector<uint8_t> m_data;
	std::atomic<uint32_t> m_writeCount{ 0 };
};

class FrontEndIndexBuffer9 final : public IDirect3DIndexBuffer9, public IBufferContent
{
public:
	FrontEndIndexBuffer9(FrontEndDevice9* device, UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool)
		: m_device(device)
	{
		m_desc.Format = format;
		m_desc.Type = D3DRTYPE_INDEXBUFFER;
		m_desc.Usage = usage;
		m_desc.Pool = pool;
		m_desc.Size = length;
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr)
			return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DResource9) || riid == __uuidof(IDirect3DIndexBuffer9))
		{
			*ppv = static_cast<IDirect3DIndexBuffer9*>(this);
			AddRef();
			return S_OK;
		}
		if (riid == __uuidof(IBufferContent))
		{
			*ppv = static_cast<IBufferContent*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID refguid, CONST void* pData, DWORD SizeOfData, DWORD Flags) override { return m_private.Set(refguid, pData, SizeOfData, Flags); }
	HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override { return m_private.Get(refguid, pData, pSizeOfData); }
	HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) override { return m_private.Free(refguid); }
	DWORD STDMETHODCALLTYPE SetPriority(DWORD p) override { const DWORD o = m_priority; m_priority = p; return o; }
	DWORD STDMETHODCALLTYPE GetPriority() override { return m_priority; }
	void STDMETHODCALLTYPE PreLoad() override {}
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_INDEXBUFFER; }

	HRESULT STDMETHODCALLTYPE Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) override
	{
		if (ppbData == nullptr)
			return D3DERR_INVALIDCALL;
		const size_t total = m_desc.Size > 0 ? m_desc.Size : 4u;
		if (OffsetToLock > total || (SizeToLock > 0 && SizeToLock > total - OffsetToLock))
			return D3DERR_INVALIDCALL;
		if (m_data.size() < total)
		{
			try
			{
				m_data.resize(total, 0);
			}
			catch (const std::bad_alloc&)
			{
				return E_OUTOFMEMORY;
			}
		}
		*ppbData = OffsetToLock < m_data.size() ? m_data.data() + OffsetToLock : m_data.data();
		if ((Flags & D3DLOCK_READONLY) == 0)
			m_writeCount.fetch_add(1, std::memory_order_relaxed);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE Unlock() override { return D3D_OK; }
	uint32_t STDMETHODCALLTYPE WriteCount() override { return m_writeCount.load(std::memory_order_relaxed); }
	const uint8_t* STDMETHODCALLTYPE Bytes() override { return m_data.data(); }
	UINT STDMETHODCALLTYPE ByteCount() override { return static_cast<UINT>(m_data.size()); }
	HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC* pDesc) override
	{
		if (pDesc == nullptr) return D3DERR_INVALIDCALL;
		*pDesc = m_desc;
		return D3D_OK;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	D3DINDEXBUFFER_DESC m_desc = {};
	DWORD m_priority = 0;
	PrivateDataStore m_private;
	std::vector<uint8_t> m_data;
	std::atomic<uint32_t> m_writeCount{ 0 };
};

class FrontEndVertexDecl9 final : public IDirect3DVertexDeclaration9
{
public:
	FrontEndVertexDecl9(FrontEndDevice9* device, const D3DVERTEXELEMENT9* elements) : m_device(device)
	{
		if (elements != nullptr)
		{
			const D3DVERTEXELEMENT9* cur = elements;
			while (cur->Stream != 0xFF)
			{
				m_elements.push_back(*cur);
				++cur;
			}
			m_elements.push_back(*cur);
		}
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DVertexDeclaration9))
		{
			*ppv = static_cast<IDirect3DVertexDeclaration9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;

	HRESULT STDMETHODCALLTYPE GetDeclaration(D3DVERTEXELEMENT9* pElement, UINT* pNumElements) override
	{
		if (pNumElements == nullptr) return D3DERR_INVALIDCALL;
		*pNumElements = static_cast<UINT>(m_elements.size());
		if (pElement != nullptr && !m_elements.empty())
			std::memcpy(pElement, m_elements.data(), m_elements.size() * sizeof(D3DVERTEXELEMENT9));
		return D3D_OK;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	std::vector<D3DVERTEXELEMENT9> m_elements;
};

class FrontEndVertexShader9 final : public IDirect3DVertexShader9
{
public:
	FrontEndVertexShader9(FrontEndDevice9* device, const DWORD* tokens) : m_device(device)
	{
		CopyShaderTokens(tokens, m_tokens);
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DVertexShader9))
		{
			*ppv = static_cast<IDirect3DVertexShader9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;

	HRESULT STDMETHODCALLTYPE GetFunction(void* pData, UINT* pSizeOfData) override
	{
		if (pSizeOfData == nullptr) return D3DERR_INVALIDCALL;
		const UINT bytes = static_cast<UINT>(m_tokens.size() * sizeof(DWORD));
		if (pData != nullptr)
		{
			if (*pSizeOfData < bytes)
			{
				*pSizeOfData = bytes;
				return D3DERR_INVALIDCALL;
			}
			if (bytes > 0)
				std::memcpy(pData, m_tokens.data(), bytes);
		}
		*pSizeOfData = bytes;
		return D3D_OK;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	std::vector<DWORD> m_tokens;
};

class FrontEndPixelShader9 final : public IDirect3DPixelShader9
{
public:
	FrontEndPixelShader9(FrontEndDevice9* device, const DWORD* tokens) : m_device(device)
	{
		CopyShaderTokens(tokens, m_tokens);
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DPixelShader9))
		{
			*ppv = static_cast<IDirect3DPixelShader9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;

	HRESULT STDMETHODCALLTYPE GetFunction(void* pData, UINT* pSizeOfData) override
	{
		if (pSizeOfData == nullptr) return D3DERR_INVALIDCALL;
		const UINT bytes = static_cast<UINT>(m_tokens.size() * sizeof(DWORD));
		if (pData != nullptr)
		{
			if (*pSizeOfData < bytes)
			{
				*pSizeOfData = bytes;
				return D3DERR_INVALIDCALL;
			}
			if (bytes > 0)
				std::memcpy(pData, m_tokens.data(), bytes);
		}
		*pSizeOfData = bytes;
		return D3D_OK;
	}

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
	std::vector<DWORD> m_tokens;
};

class FrontEndStateBlock9 final : public IDirect3DStateBlock9
{
public:
	explicit FrontEndStateBlock9(FrontEndDevice9* device) : m_device(device) {}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DStateBlock9))
		{
			*ppv = static_cast<IDirect3DStateBlock9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE Capture() override;
	HRESULT STDMETHODCALLTYPE Apply() override;

	void CaptureAll(D3DSTATEBLOCKTYPE type);

	void RecordTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX& mat)
	{
		for (auto& kv : transforms)
		{
			if (kv.first == state)
			{
				kv.second = mat;
				return;
			}
		}
		transforms.push_back({ state, mat });
	}

	DWORD rsValues[kMaxRenderStates] = {};
	bool rsHas[kMaxRenderStates] = {};
	DWORD samplerValues[kMaxSamplers][kMaxSamplerStates] = {};
	bool samplerHas[kMaxSamplers][kMaxSamplerStates] = {};
	DWORD tssValues[kMaxTextureStages][kMaxTssStates] = {};
	bool tssHas[kMaxTextureStages][kMaxTssStates] = {};
	std::vector<std::pair<D3DTRANSFORMSTATETYPE, D3DMATRIX>> transforms;
	ComRef<IDirect3DBaseTexture9> textures[kMaxSamplers];
	bool texHas[kMaxSamplers] = {};
	ComRef<IDirect3DVertexBuffer9> streamVb[kMaxStreams];
	UINT streamOffset[kMaxStreams] = {};
	UINT streamStride[kMaxStreams] = {};
	bool streamHas[kMaxStreams] = {};
	bool hasIndices = false;
	ComRef<IDirect3DIndexBuffer9> indices;
	bool hasFvf = false;
	DWORD fvf = 0;
	bool hasDecl = false;
	ComRef<IDirect3DVertexDeclaration9> decl;
	bool hasVs = false;
	ComRef<IDirect3DVertexShader9> vs;
	bool hasPs = false;
	ComRef<IDirect3DPixelShader9> ps;
	bool hasViewport = false;
	D3DVIEWPORT9 viewport = {};
	bool hasScissor = false;
	RECT scissor = {};
	float vsConstF[kMaxVsConstF * 4] = {};
	bool vsConstFHas[kMaxVsConstF] = {};
	float psConstF[kMaxPsConstF * 4] = {};
	bool psConstFHas[kMaxPsConstF] = {};

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
};

class FrontEndSwapChain9 final : public IDirect3DSwapChain9
{
public:
	FrontEndSwapChain9(FrontEndDevice9* device) : m_device(device)
	{
		static std::once_flag once;
		std::call_once(once, [this]() { RegisterVTable(this, 10); });
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DSwapChain9))
		{
			*ppv = static_cast<IDirect3DSwapChain9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE Present(CONST RECT* pSourceRect, CONST RECT* pDestRect,
		HWND hDestWindowOverride, CONST RGNDATA* pDirtyRegion, DWORD) override;
	HRESULT STDMETHODCALLTYPE GetFrontBufferData(IDirect3DSurface9*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9** ppBackBuffer) override;
	HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS* pRasterStatus) override
	{
		if (pRasterStatus) *pRasterStatus = {};
		return D3D_OK;
	}
	HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE* pMode) override;
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppDevice) override;
	HRESULT STDMETHODCALLTYPE GetPresentParameters(D3DPRESENT_PARAMETERS* pPresentationParameters) override;

private:
	volatile LONG m_refs = 1;
	FrontEndDevice9* m_device = nullptr;
};

class FrontEndDevice9 final : public IDirect3DDevice9
{
public:
	FrontEndDevice9(FrontEndD3D9* d3d9, UINT adapter, D3DDEVTYPE deviceType, HWND focusWindow, DWORD behaviorFlags,
		const D3DPRESENT_PARAMETERS& params);

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DDevice9))
		{
			*ppv = static_cast<IDirect3DDevice9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override
	{
		g_hookAnchor = 0x201D;
		return D3D_OK;
	}
	UINT STDMETHODCALLTYPE GetAvailableTextureMem() override { return 1024u * 1024u * 1024u; }
	HRESULT STDMETHODCALLTYPE EvictManagedResources() override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D9** ppD3D9) override;
	HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS9* pCaps) override;
	HRESULT STDMETHODCALLTYPE GetDisplayMode(UINT iSwapChain, D3DDISPLAYMODE* pMode) override;
	HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* pParameters) override
	{
		if (pParameters == nullptr) return D3DERR_INVALIDCALL;
		pParameters->AdapterOrdinal = m_adapter;
		pParameters->DeviceType = m_deviceType;
		pParameters->hFocusWindow = m_focusWindow;
		pParameters->BehaviorFlags = m_behaviorFlags;
		return D3D_OK;
	}
	HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT, UINT, IDirect3DSurface9*) override { return D3D_OK; }
	void STDMETHODCALLTYPE SetCursorPosition(int, int, DWORD) override {}
	BOOL STDMETHODCALLTYPE ShowCursor(BOOL) override { return TRUE; }
	HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**) override { return E_NOTIMPL; }
	HRESULT STDMETHODCALLTYPE GetSwapChain(UINT iSwapChain, IDirect3DSwapChain9** pSwapChain) override
	{
		if (iSwapChain != 0 || pSwapChain == nullptr) return D3DERR_INVALIDCALL;
		m_swapChain->AddRef();
		*pSwapChain = m_swapChain.Get();
		return D3D_OK;
	}
	UINT STDMETHODCALLTYPE GetNumberOfSwapChains() override { return 1; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS* pPresentationParameters) override
	{
		g_hookAnchor = 0x2001;
		if (pPresentationParameters == nullptr)
			return D3DERR_INVALIDCALL;

		InitTargets(*pPresentationParameters);
		WindowPlacement::Apply(m_presentParams.hDeviceWindow, m_presentParams);
		*pPresentationParameters = m_presentParams;
		InitDefaultState();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE Present(CONST RECT*, CONST RECT*, HWND, CONST RGNDATA*) override
	{
		g_hookAnchor = 0x2002;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE, IDirect3DSurface9** ppBackBuffer) override
	{
		g_hookAnchor = 0x2011;
		if (iSwapChain != 0 || iBackBuffer != 0 || ppBackBuffer == nullptr || !m_backBuffer)
			return D3DERR_INVALIDCALL;
		m_backBuffer->AddRef();
		*ppBackBuffer = m_backBuffer.Get();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetRasterStatus(UINT, D3DRASTER_STATUS* pRasterStatus) override
	{
		if (pRasterStatus) *pRasterStatus = {};
		return D3D_OK;
	}
	HRESULT STDMETHODCALLTYPE SetDialogBoxMode(BOOL) override { return D3D_OK; }
	void STDMETHODCALLTYPE SetGammaRamp(UINT, DWORD, CONST D3DGAMMARAMP*) override {}
	void STDMETHODCALLTYPE GetGammaRamp(UINT, D3DGAMMARAMP* pRamp) override { if (pRamp) std::memset(pRamp, 0, sizeof(*pRamp)); }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateTexture(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format,
		D3DPOOL Pool, IDirect3DTexture9** ppTexture, HANDLE*) override
	{
		g_hookAnchor = 0x2003;
		if (ppTexture == nullptr)
			return D3DERR_INVALIDCALL;
		try
		{
			*ppTexture = new FrontEndTexture9(this, Width, Height, Levels, Usage, Format, Pool);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppTexture = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	HRESULT STDMETHODCALLTYPE CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9** ppTex, HANDLE*) override
	{
		if (ppTex != nullptr) *ppTex = nullptr;
		return E_NOTIMPL;
	}
	HRESULT STDMETHODCALLTYPE CreateCubeTexture(UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9** ppTex, HANDLE*) override
	{
		if (ppTex != nullptr) *ppTex = nullptr;
		return E_NOTIMPL;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateVertexBuffer(UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool,
		IDirect3DVertexBuffer9** ppVertexBuffer, HANDLE*) override
	{
		g_hookAnchor = 0x2012;
		if (ppVertexBuffer == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			*ppVertexBuffer = new FrontEndVertexBuffer9(this, Length, Usage, FVF, Pool);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppVertexBuffer = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateIndexBuffer(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
		IDirect3DIndexBuffer9** ppIndexBuffer, HANDLE*) override
	{
		g_hookAnchor = 0x2013;
		if (ppIndexBuffer == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			*ppIndexBuffer = new FrontEndIndexBuffer9(this, Length, Usage, Format, Pool);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppIndexBuffer = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateRenderTarget(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample,
		DWORD MultisampleQuality, BOOL, IDirect3DSurface9** ppSurface, HANDLE*) override
	{
		g_hookAnchor = 0x2004;
		if (ppSurface == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			D3DSURFACE_DESC desc = { Format, D3DRTYPE_SURFACE, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, MultiSample, MultisampleQuality, Width, Height };
			*ppSurface = new FrontEndSurface9(this, nullptr, desc);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppSurface = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateDepthStencilSurface(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample,
		DWORD MultisampleQuality, BOOL, IDirect3DSurface9** ppSurface, HANDLE*) override
	{
		g_hookAnchor = 0x2005;
		if (ppSurface == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			D3DSURFACE_DESC desc = { Format, D3DRTYPE_SURFACE, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, MultiSample, MultisampleQuality, Width, Height };
			*ppSurface = new FrontEndSurface9(this, nullptr, desc);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppSurface = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DSurface9* pSourceSurface, CONST RECT* pSourceRect,
		IDirect3DSurface9* pDestinationSurface, CONST POINT* pDestPoint) override
	{
		g_hookAnchor = 0x2014;
		if (pSourceSurface == nullptr || pDestinationSurface == nullptr)
			return D3DERR_INVALIDCALL;

		void* const* const srcVtable = *reinterpret_cast<void* const* const*>(pSourceSurface);
		void* const* const dstVtable = *reinterpret_cast<void* const* const*>(pDestinationSurface);
		if (srcVtable == nullptr || dstVtable == nullptr || !OwnsVTableEntry(srcVtable[0]) || !OwnsVTableEntry(dstVtable[0]))
			return D3DERR_INVALIDCALL;

		auto* src = static_cast<FrontEndSurface9*>(pSourceSurface);
		auto* dst = static_cast<FrontEndSurface9*>(pDestinationSurface);
		if (src->Desc().Format != dst->Desc().Format)
			return D3DERR_INVALIDCALL;

		LONG sx = 0;
		LONG sy = 0;
		LONG sw = static_cast<LONG>(src->Desc().Width);
		LONG sh = static_cast<LONG>(src->Desc().Height);
		if (pSourceRect != nullptr)
		{
			sx = pSourceRect->left;
			sy = pSourceRect->top;
			sw = pSourceRect->right - pSourceRect->left;
			sh = pSourceRect->bottom - pSourceRect->top;
		}

		const LONG dx = pDestPoint != nullptr ? pDestPoint->x : 0;
		const LONG dy = pDestPoint != nullptr ? pDestPoint->y : 0;
		if (sx < 0 || sy < 0 || dx < 0 || dy < 0 || sw <= 0 || sh <= 0 ||
			static_cast<UINT>(sx + sw) > src->Desc().Width || static_cast<UINT>(sy + sh) > src->Desc().Height ||
			static_cast<UINT>(dx + sw) > dst->Desc().Width || static_cast<UINT>(dy + sh) > dst->Desc().Height)
		{
			return D3DERR_INVALIDCALL;
		}

		src->LockAccess();
		if (dst != src)
			dst->LockAccess();

		const bool ok = src->EnsurePixelsLocked() && dst->EnsurePixelsLocked();
		if (ok)
		{
			const UINT block = src->BlockDim();
			const UINT rows = (static_cast<UINT>(sh) + block - 1) / block;
			const size_t copyBytes = static_cast<size_t>((static_cast<UINT>(sw) + block - 1) / block) * src->UnitBytes();
			const size_t srcXOff = static_cast<size_t>(static_cast<UINT>(sx) / block) * src->UnitBytes();
			const size_t dstXOff = static_cast<size_t>(static_cast<UINT>(dx) / block) * dst->UnitBytes();

			if (srcXOff + copyBytes <= src->Pitch() && dstXOff + copyBytes <= dst->Pitch())
			{
				for (UINT r = 0; r < rows; ++r)
				{
					const UINT sr = static_cast<UINT>(sy) / block + r;
					const UINT dr = static_cast<UINT>(dy) / block + r;
					if (sr >= src->Rows() || dr >= dst->Rows())
						break;
					std::memcpy(dst->PixelsLocked() + static_cast<size_t>(dr) * dst->Pitch() + dstXOff,
						src->PixelsLocked() + static_cast<size_t>(sr) * src->Pitch() + srcXOff,
						copyBytes);
				}
				dst->MarkWritten();
			}
		}

		if (dst != src)
			dst->UnlockAccess();
		src->UnlockAccess();

		if (!ok)
			return E_OUTOFMEMORY;

		NotifyParentTextureWrite(dst->ParentTexture(), 0);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE UpdateTexture(IDirect3DBaseTexture9* pSourceTexture, IDirect3DBaseTexture9* pDestinationTexture) override
	{
		if (pSourceTexture == nullptr || pDestinationTexture == nullptr ||
			pSourceTexture->GetType() != D3DRTYPE_TEXTURE || pDestinationTexture->GetType() != D3DRTYPE_TEXTURE)
		{
			return D3DERR_INVALIDCALL;
		}

		auto* src = static_cast<FrontEndTexture9*>(pSourceTexture);
		auto* dst = static_cast<FrontEndTexture9*>(pDestinationTexture);
		const UINT levels = src->GetLevelCount() < dst->GetLevelCount() ? src->GetLevelCount() : dst->GetLevelCount();
		for (UINT i = 0; i < levels; ++i)
		{
			FrontEndSurface9* s = src->LevelSurface(i);
			FrontEndSurface9* d = dst->LevelSurface(i);
			if (s != nullptr && d != nullptr)
				UpdateSurface(s, nullptr, d, nullptr);
		}
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DSurface9*, IDirect3DSurface9*) override
	{
		g_hookAnchor = 0x2015;
		return D3D_OK;
	}
	HRESULT STDMETHODCALLTYPE GetFrontBufferData(UINT, IDirect3DSurface9*) override { return D3D_OK; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DSurface9*, CONST RECT*, IDirect3DSurface9*, CONST RECT*, D3DTEXTUREFILTERTYPE) override
	{
		g_hookAnchor = 0x2006;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DSurface9*, CONST RECT*, D3DCOLOR) override
	{
		g_hookAnchor = 0x2016;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE CreateOffscreenPlainSurface(UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool,
		IDirect3DSurface9** ppSurface, HANDLE*) override
	{
		if (ppSurface == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			D3DSURFACE_DESC desc = { Format, D3DRTYPE_SURFACE, 0, Pool, D3DMULTISAMPLE_NONE, 0, Width, Height };
			*ppSurface = new FrontEndSurface9(this, nullptr, desc);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppSurface = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9* pRenderTarget) override
	{
		g_hookAnchor = 0x2007;
		if (RenderTargetIndex >= kMaxRts) return D3DERR_INVALIDCALL;
		if (RenderTargetIndex == 0 && pRenderTarget == nullptr) return D3DERR_INVALIDCALL;
		m_renderTargets[RenderTargetIndex] = ComRef<IDirect3DSurface9>::Share(pRenderTarget);
		if (RenderTargetIndex == 0)
		{
			D3DSURFACE_DESC desc = {};
			if (SUCCEEDED(pRenderTarget->GetDesc(&desc)))
				m_viewport = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9** ppRenderTarget) override
	{
		if (RenderTargetIndex >= kMaxRts || ppRenderTarget == nullptr) return D3DERR_INVALIDCALL;
		if (!m_renderTargets[RenderTargetIndex])
		{
			*ppRenderTarget = nullptr;
			return D3DERR_NOTFOUND;
		}
		m_renderTargets[RenderTargetIndex]->AddRef();
		*ppRenderTarget = m_renderTargets[RenderTargetIndex].Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DSurface9* pNewZStencil) override
	{
		g_hookAnchor = 0x2008;
		m_depthStencil = ComRef<IDirect3DSurface9>::Share(pNewZStencil);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface9** ppZStencilSurface) override
	{
		if (ppZStencilSurface == nullptr) return D3DERR_INVALIDCALL;
		if (!m_depthStencil)
		{
			*ppZStencilSurface = nullptr;
			return D3DERR_NOTFOUND;
		}
		m_depthStencil->AddRef();
		*ppZStencilSurface = m_depthStencil.Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE BeginScene() override
	{
		g_hookAnchor = 0x201E;
		return D3D_OK;
	}
	__declspec(noinline) HRESULT STDMETHODCALLTYPE EndScene() override
	{
		g_hookAnchor = 0x201F;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE Clear(DWORD, CONST D3DRECT*, DWORD, D3DCOLOR, float, DWORD) override
	{
		g_hookAnchor = 0x2009;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE State, CONST D3DMATRIX* pMatrix) override
	{
		if (pMatrix == nullptr) return D3DERR_INVALIDCALL;
		if (m_recording) { m_recording->RecordTransform(State, *pMatrix); return D3D_OK; }
		m_transforms[State] = *pMatrix;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX* pMatrix) override
	{
		if (pMatrix == nullptr) return D3DERR_INVALIDCALL;
		const auto it = m_transforms.find(State);
		*pMatrix = it != m_transforms.end() ? it->second : IdentityMatrix();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE, CONST D3DMATRIX*) override { return D3D_OK; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetViewport(CONST D3DVIEWPORT9* pViewport) override
	{
		g_hookAnchor = 0x200A;
		if (pViewport == nullptr) return D3DERR_INVALIDCALL;
		if (m_recording) { m_recording->hasViewport = true; m_recording->viewport = *pViewport; return D3D_OK; }
		m_viewport = *pViewport;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetViewport(D3DVIEWPORT9* pViewport) override
	{
		g_hookAnchor = 0x2017;
		if (pViewport == nullptr) return D3DERR_INVALIDCALL;
		*pViewport = m_viewport;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetMaterial(CONST D3DMATERIAL9* pMaterial) override { if (pMaterial) m_material = *pMaterial; return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetMaterial(D3DMATERIAL9* pMaterial) override { if (pMaterial) *pMaterial = m_material; return D3D_OK; }
	HRESULT STDMETHODCALLTYPE SetLight(DWORD, CONST D3DLIGHT9*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetLight(DWORD, D3DLIGHT9* pLight) override { if (pLight) *pLight = {}; return D3D_OK; }
	HRESULT STDMETHODCALLTYPE LightEnable(DWORD, BOOL) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD, BOOL* pEnable) override { if (pEnable) *pEnable = FALSE; return D3D_OK; }
	HRESULT STDMETHODCALLTYPE SetClipPlane(DWORD, CONST float*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetClipPlane(DWORD, float*) override { return D3D_OK; }

	HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE State, DWORD Value) override
	{
		if (m_recording)
		{
			if (static_cast<UINT>(State) < kMaxRenderStates)
			{
				m_recording->rsHas[State] = true;
				m_recording->rsValues[State] = Value;
			}
			return D3D_OK;
		}
		if (static_cast<UINT>(State) < kMaxRenderStates)
			m_renderStates[State] = Value;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE State, DWORD* pValue) override
	{
		if (pValue == nullptr) return D3DERR_INVALIDCALL;
		*pValue = static_cast<UINT>(State) < kMaxRenderStates ? m_renderStates[State] : 0;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9** ppSB) override
	{
		if (ppSB == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			auto* sb = new FrontEndStateBlock9(this);
			sb->CaptureAll(Type);
			*ppSB = sb;
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppSB = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	HRESULT STDMETHODCALLTYPE BeginStateBlock() override
	{
		if (m_recording) return D3DERR_INVALIDCALL;
		try
		{
			*m_recording.Out() = new FrontEndStateBlock9(this);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			return E_OUTOFMEMORY;
		}
	}

	HRESULT STDMETHODCALLTYPE EndStateBlock(IDirect3DStateBlock9** ppSB) override
	{
		if (!m_recording || ppSB == nullptr) return D3DERR_INVALIDCALL;
		m_recording->AddRef();
		*ppSB = m_recording.Get();
		m_recording.Reset();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetClipStatus(CONST D3DCLIPSTATUS9*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetClipStatus(D3DCLIPSTATUS9* p) override { if (p) *p = {}; return D3D_OK; }

	HRESULT STDMETHODCALLTYPE GetTexture(DWORD Stage, IDirect3DBaseTexture9** ppTexture) override
	{
		if (Stage >= kMaxSamplers || ppTexture == nullptr) return D3DERR_INVALIDCALL;
		if (m_textures[Stage]) m_textures[Stage]->AddRef();
		*ppTexture = m_textures[Stage].Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetTexture(DWORD Stage, IDirect3DBaseTexture9* pTexture) override
	{
		g_hookAnchor = 0x200B;
		if (Stage >= kMaxSamplers) return D3DERR_INVALIDCALL;
		if (m_recording)
		{
			m_recording->texHas[Stage] = true;
			m_recording->textures[Stage] = ComRef<IDirect3DBaseTexture9>::Share(pTexture);
			return D3D_OK;
		}
		m_textures[Stage] = ComRef<IDirect3DBaseTexture9>::Share(pTexture);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD* pValue) override
	{
		if (pValue == nullptr) return D3DERR_INVALIDCALL;
		*pValue = (Stage < kMaxTextureStages && static_cast<UINT>(Type) < kMaxTssStates) ? m_tss[Stage][Type] : 0;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) override
	{
		if (m_recording)
		{
			if (Stage < kMaxTextureStages && static_cast<UINT>(Type) < kMaxTssStates)
			{
				m_recording->tssHas[Stage][Type] = true;
				m_recording->tssValues[Stage][Type] = Value;
			}
			return D3D_OK;
		}
		if (Stage < kMaxTextureStages && static_cast<UINT>(Type) < kMaxTssStates)
			m_tss[Stage][Type] = Value;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD* pValue) override
	{
		if (pValue == nullptr) return D3DERR_INVALIDCALL;
		*pValue = (Sampler < kMaxSamplers && static_cast<UINT>(Type) < kMaxSamplerStates) ? m_samplers[Sampler][Type] : 0;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) override
	{
		if (m_recording)
		{
			if (Sampler < kMaxSamplers && static_cast<UINT>(Type) < kMaxSamplerStates)
			{
				m_recording->samplerHas[Sampler][Type] = true;
				m_recording->samplerValues[Sampler][Type] = Value;
			}
			return D3D_OK;
		}
		if (Sampler < kMaxSamplers && static_cast<UINT>(Type) < kMaxSamplerStates)
			m_samplers[Sampler][Type] = Value;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE ValidateDevice(DWORD* pNumPasses) override { if (pNumPasses) *pNumPasses = 1; return D3D_OK; }
	HRESULT STDMETHODCALLTYPE SetPaletteEntries(UINT, CONST PALETTEENTRY*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetPaletteEntries(UINT, PALETTEENTRY*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE SetCurrentTexturePalette(UINT) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetCurrentTexturePalette(UINT* p) override { if (p) *p = 0; return D3D_OK; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetScissorRect(CONST RECT* pRect) override
	{
		g_hookAnchor = 0x200C;
		if (pRect == nullptr) return D3DERR_INVALIDCALL;
		if (m_recording) { m_recording->hasScissor = true; m_recording->scissor = *pRect; return D3D_OK; }
		m_scissor = *pRect;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE GetScissorRect(RECT* pRect) override
	{
		g_hookAnchor = 0x2018;
		if (pRect == nullptr) return D3DERR_INVALIDCALL;
		*pRect = m_scissor;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetSoftwareVertexProcessing(BOOL) override { return D3D_OK; }
	BOOL STDMETHODCALLTYPE GetSoftwareVertexProcessing() override { return FALSE; }
	HRESULT STDMETHODCALLTYPE SetNPatchMode(float) override { return D3D_OK; }
	float STDMETHODCALLTYPE GetNPatchMode() override { return 0.0f; }

	__declspec(noinline) HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE, UINT, UINT) override
	{
		g_hookAnchor = 0x200D;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT) override
	{
		g_hookAnchor = 0x200E;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(D3DPRIMITIVETYPE, UINT, CONST void*, UINT) override
	{
		g_hookAnchor = 0x200F;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT, CONST void*,
		D3DFORMAT, CONST void*, UINT) override
	{
		g_hookAnchor = 0x2010;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD) override { return D3D_OK; }

	HRESULT STDMETHODCALLTYPE CreateVertexDeclaration(CONST D3DVERTEXELEMENT9* pVertexElements, IDirect3DVertexDeclaration9** ppDecl) override
	{
		if (ppDecl == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			*ppDecl = new FrontEndVertexDecl9(this, pVertexElements);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppDecl = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetVertexDeclaration(IDirect3DVertexDeclaration9* pDecl) override
	{
		g_hookAnchor = 0x2019;
		if (m_recording) { m_recording->hasDecl = true; m_recording->decl = ComRef<IDirect3DVertexDeclaration9>::Share(pDecl); return D3D_OK; }
		m_decl = ComRef<IDirect3DVertexDeclaration9>::Share(pDecl);
		if (pDecl != nullptr)
			m_fvf = 0;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetVertexDeclaration(IDirect3DVertexDeclaration9** ppDecl) override
	{
		if (ppDecl == nullptr) return D3DERR_INVALIDCALL;
		if (m_decl) m_decl->AddRef();
		*ppDecl = m_decl.Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE SetFVF(DWORD FVF) override
	{
		g_hookAnchor = 0x201A;
		if (m_recording) { m_recording->hasFvf = true; m_recording->fvf = FVF; return D3D_OK; }
		m_fvf = FVF;
		if (FVF != 0)
			m_decl.Reset();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetFVF(DWORD* pFVF) override
	{
		if (pFVF == nullptr) return D3DERR_INVALIDCALL;
		*pFVF = m_fvf;
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateVertexShader(CONST DWORD* pFunction, IDirect3DVertexShader9** ppShader) override
	{
		g_hookAnchor = 0x201B;
		if (ppShader == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			*ppShader = new FrontEndVertexShader9(this, pFunction);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppShader = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* pShader) override
	{
		if (m_recording) { m_recording->hasVs = true; m_recording->vs = ComRef<IDirect3DVertexShader9>::Share(pShader); return D3D_OK; }
		m_vs = ComRef<IDirect3DVertexShader9>::Share(pShader);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetVertexShader(IDirect3DVertexShader9** ppShader) override
	{
		if (ppShader == nullptr) return D3DERR_INVALIDCALL;
		if (m_vs) m_vs->AddRef();
		*ppShader = m_vs.Get();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT StartRegister, CONST float* pConstantData, UINT Vector4fCount) override
	{
		if (pConstantData == nullptr) return D3DERR_INVALIDCALL;
		if (StartRegister >= kMaxVsConstF) return D3D_OK;
		const UINT maxCount = kMaxVsConstF - StartRegister;
		const UINT count = Vector4fCount <= maxCount ? Vector4fCount : maxCount;
		if (m_recording)
		{
			std::memcpy(&m_recording->vsConstF[StartRegister * 4], pConstantData, count * 4 * sizeof(float));
			for (UINT i = 0; i < count; ++i)
				m_recording->vsConstFHas[StartRegister + i] = true;
			return D3D_OK;
		}
		std::memcpy(&m_vsConstF[StartRegister * 4], pConstantData, count * 4 * sizeof(float));
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetVertexShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) override
	{
		if (pConstantData == nullptr) return D3DERR_INVALIDCALL;
		if (StartRegister < kMaxVsConstF)
		{
			const UINT maxCount = kMaxVsConstF - StartRegister;
			const UINT count = Vector4fCount <= maxCount ? Vector4fCount : maxCount;
			std::memcpy(pConstantData, &m_vsConstF[StartRegister * 4], count * 4 * sizeof(float));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT StartRegister, CONST int* pConstantData, UINT Vector4iCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstI)
		{
			const UINT maxCount = kMaxConstI - StartRegister;
			const UINT count = Vector4iCount <= maxCount ? Vector4iCount : maxCount;
			std::memcpy(&m_vsConstI[StartRegister * 4], pConstantData, count * 4 * sizeof(int));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetVertexShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstI)
		{
			const UINT maxCount = kMaxConstI - StartRegister;
			const UINT count = Vector4iCount <= maxCount ? Vector4iCount : maxCount;
			std::memcpy(pConstantData, &m_vsConstI[StartRegister * 4], count * 4 * sizeof(int));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT StartRegister, CONST BOOL* pConstantData, UINT BoolCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstB)
		{
			const UINT maxCount = kMaxConstB - StartRegister;
			const UINT count = BoolCount <= maxCount ? BoolCount : maxCount;
			std::memcpy(&m_vsConstB[StartRegister], pConstantData, count * sizeof(BOOL));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetVertexShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstB)
		{
			const UINT maxCount = kMaxConstB - StartRegister;
			const UINT count = BoolCount <= maxCount ? BoolCount : maxCount;
			std::memcpy(pConstantData, &m_vsConstB[StartRegister], count * sizeof(BOOL));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9* pStreamData, UINT OffsetInBytes, UINT Stride) override
	{
		if (StreamNumber >= kMaxStreams) return D3DERR_INVALIDCALL;
		if (m_recording)
		{
			m_recording->streamHas[StreamNumber] = true;
			m_recording->streamVb[StreamNumber] = ComRef<IDirect3DVertexBuffer9>::Share(pStreamData);
			m_recording->streamOffset[StreamNumber] = OffsetInBytes;
			m_recording->streamStride[StreamNumber] = Stride;
			return D3D_OK;
		}
		m_streams[StreamNumber].vb = ComRef<IDirect3DVertexBuffer9>::Share(pStreamData);
		m_streams[StreamNumber].offset = OffsetInBytes;
		m_streams[StreamNumber].stride = Stride;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9** ppStreamData, UINT* pOffsetInBytes, UINT* pStride) override
	{
		if (StreamNumber >= kMaxStreams || ppStreamData == nullptr) return D3DERR_INVALIDCALL;
		if (m_streams[StreamNumber].vb) m_streams[StreamNumber].vb->AddRef();
		*ppStreamData = m_streams[StreamNumber].vb.Get();
		if (pOffsetInBytes != nullptr) *pOffsetInBytes = m_streams[StreamNumber].offset;
		if (pStride != nullptr) *pStride = m_streams[StreamNumber].stride;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetStreamSourceFreq(UINT, UINT) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE GetStreamSourceFreq(UINT, UINT* p) override { if (p) *p = 1; return D3D_OK; }

	HRESULT STDMETHODCALLTYPE SetIndices(IDirect3DIndexBuffer9* pIndexData) override
	{
		if (m_recording)
		{
			m_recording->hasIndices = true;
			m_recording->indices = ComRef<IDirect3DIndexBuffer9>::Share(pIndexData);
			return D3D_OK;
		}
		m_indices = ComRef<IDirect3DIndexBuffer9>::Share(pIndexData);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetIndices(IDirect3DIndexBuffer9** ppIndexData) override
	{
		if (ppIndexData == nullptr) return D3DERR_INVALIDCALL;
		if (m_indices) m_indices->AddRef();
		*ppIndexData = m_indices.Get();
		return D3D_OK;
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreatePixelShader(CONST DWORD* pFunction, IDirect3DPixelShader9** ppShader) override
	{
		g_hookAnchor = 0x201C;
		if (ppShader == nullptr) return D3DERR_INVALIDCALL;
		try
		{
			*ppShader = new FrontEndPixelShader9(this, pFunction);
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppShader = nullptr;
			return E_OUTOFMEMORY;
		}
	}

	HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* pShader) override
	{
		if (m_recording) { m_recording->hasPs = true; m_recording->ps = ComRef<IDirect3DPixelShader9>::Share(pShader); return D3D_OK; }
		m_ps = ComRef<IDirect3DPixelShader9>::Share(pShader);
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetPixelShader(IDirect3DPixelShader9** ppShader) override
	{
		if (ppShader == nullptr) return D3DERR_INVALIDCALL;
		if (m_ps) m_ps->AddRef();
		*ppShader = m_ps.Get();
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT StartRegister, CONST float* pConstantData, UINT Vector4fCount) override
	{
		if (pConstantData == nullptr) return D3DERR_INVALIDCALL;
		if (StartRegister >= kMaxPsConstF) return D3D_OK;
		const UINT maxCount = kMaxPsConstF - StartRegister;
		const UINT count = Vector4fCount <= maxCount ? Vector4fCount : maxCount;
		if (m_recording)
		{
			std::memcpy(&m_recording->psConstF[StartRegister * 4], pConstantData, count * 4 * sizeof(float));
			for (UINT i = 0; i < count; ++i)
				m_recording->psConstFHas[StartRegister + i] = true;
			return D3D_OK;
		}
		std::memcpy(&m_psConstF[StartRegister * 4], pConstantData, count * 4 * sizeof(float));
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetPixelShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) override
	{
		if (pConstantData == nullptr) return D3DERR_INVALIDCALL;
		if (StartRegister < kMaxPsConstF)
		{
			const UINT maxCount = kMaxPsConstF - StartRegister;
			const UINT count = Vector4fCount <= maxCount ? Vector4fCount : maxCount;
			std::memcpy(pConstantData, &m_psConstF[StartRegister * 4], count * 4 * sizeof(float));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT StartRegister, CONST int* pConstantData, UINT Vector4iCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstI)
		{
			const UINT maxCount = kMaxConstI - StartRegister;
			const UINT count = Vector4iCount <= maxCount ? Vector4iCount : maxCount;
			std::memcpy(&m_psConstI[StartRegister * 4], pConstantData, count * 4 * sizeof(int));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetPixelShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstI)
		{
			const UINT maxCount = kMaxConstI - StartRegister;
			const UINT count = Vector4iCount <= maxCount ? Vector4iCount : maxCount;
			std::memcpy(pConstantData, &m_psConstI[StartRegister * 4], count * 4 * sizeof(int));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT StartRegister, CONST BOOL* pConstantData, UINT BoolCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstB)
		{
			const UINT maxCount = kMaxConstB - StartRegister;
			const UINT count = BoolCount <= maxCount ? BoolCount : maxCount;
			std::memcpy(&m_psConstB[StartRegister], pConstantData, count * sizeof(BOOL));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetPixelShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) override
	{
		if (pConstantData != nullptr && StartRegister < kMaxConstB)
		{
			const UINT maxCount = kMaxConstB - StartRegister;
			const UINT count = BoolCount <= maxCount ? BoolCount : maxCount;
			std::memcpy(pConstantData, &m_psConstB[StartRegister], count * sizeof(BOOL));
		}
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE DrawRectPatch(UINT, CONST float*, CONST D3DRECTPATCH_INFO*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE DrawTriPatch(UINT, CONST float*, CONST D3DTRIPATCH_INFO*) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE DeletePatch(UINT) override { return D3D_OK; }
	HRESULT STDMETHODCALLTYPE CreateQuery(D3DQUERYTYPE, IDirect3DQuery9** ppQuery) override
	{
		if (ppQuery != nullptr) *ppQuery = nullptr;
		return D3DERR_NOTAVAILABLE;
	}

	const D3DPRESENT_PARAMETERS& PresentParams() const { return m_presentParams; }

private:
	struct Stream
	{
		ComRef<IDirect3DVertexBuffer9> vb;
		UINT offset = 0;
		UINT stride = 0;
	};

	void InitTargets(const D3DPRESENT_PARAMETERS& params)
	{
		m_presentParams = params;
		if (m_presentParams.hDeviceWindow == nullptr)
			m_presentParams.hDeviceWindow = m_focusWindow;

		if (m_presentParams.BackBufferWidth == 0 || m_presentParams.BackBufferHeight == 0)
		{
			RECT client = {};
			if (m_presentParams.hDeviceWindow != nullptr && GetClientRect(m_presentParams.hDeviceWindow, &client) &&
				client.right > client.left && client.bottom > client.top)
			{
				m_presentParams.BackBufferWidth = static_cast<UINT>(client.right - client.left);
				m_presentParams.BackBufferHeight = static_cast<UINT>(client.bottom - client.top);
			}
			else
			{
				m_presentParams.BackBufferWidth = 1280;
				m_presentParams.BackBufferHeight = 720;
			}
		}

		if (m_presentParams.BackBufferFormat == D3DFMT_UNKNOWN)
			m_presentParams.BackBufferFormat = D3DFMT_A8R8G8B8;

		if (m_presentParams.BackBufferCount == 0)
			m_presentParams.BackBufferCount = 1;

		D3DSURFACE_DESC bb = {
			m_presentParams.BackBufferFormat, D3DRTYPE_SURFACE, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT,
			m_presentParams.MultiSampleType, m_presentParams.MultiSampleQuality,
			m_presentParams.BackBufferWidth, m_presentParams.BackBufferHeight
		};
		*m_backBuffer.Out() = new FrontEndSurface9(this, nullptr, bb);
		m_renderTargets[0] = ComRef<IDirect3DSurface9>::Share(m_backBuffer.Get());
		for (UINT i = 1; i < kMaxRts; ++i)
			m_renderTargets[i].Reset();

		m_autoDepth.Reset();
		if (m_presentParams.EnableAutoDepthStencil)
		{
			D3DSURFACE_DESC ds = {
				m_presentParams.AutoDepthStencilFormat != D3DFMT_UNKNOWN ? m_presentParams.AutoDepthStencilFormat : D3DFMT_D16,
				D3DRTYPE_SURFACE, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT,
				m_presentParams.MultiSampleType, m_presentParams.MultiSampleQuality,
				m_presentParams.BackBufferWidth, m_presentParams.BackBufferHeight
			};
			*m_autoDepth.Out() = new FrontEndSurface9(this, nullptr, ds);
		}
		m_depthStencil = ComRef<IDirect3DSurface9>::Share(m_autoDepth.Get());
		m_viewport = { 0, 0, m_presentParams.BackBufferWidth, m_presentParams.BackBufferHeight, 0.0f, 1.0f };
		m_scissor = { 0, 0, static_cast<LONG>(m_presentParams.BackBufferWidth), static_cast<LONG>(m_presentParams.BackBufferHeight) };
	}

	void InitDefaultState()
	{
		m_recording.Reset();
		for (ComRef<IDirect3DBaseTexture9>& tex : m_textures)
			tex.Reset();
		for (Stream& stream : m_streams)
		{
			stream.vb.Reset();
			stream.offset = 0;
			stream.stride = 0;
		}
		m_indices.Reset();
		m_decl.Reset();
		m_vs.Reset();
		m_ps.Reset();
		m_fvf = 0;

		std::memset(m_renderStates, 0, sizeof(m_renderStates));
		m_renderStates[D3DRS_ZENABLE] = m_presentParams.EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;
		m_renderStates[D3DRS_FILLMODE] = D3DFILL_SOLID;
		m_renderStates[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
		m_renderStates[D3DRS_ZWRITEENABLE] = TRUE;
		m_renderStates[D3DRS_ALPHATESTENABLE] = FALSE;
		m_renderStates[D3DRS_LASTPIXEL] = TRUE;
		m_renderStates[D3DRS_SRCBLEND] = D3DBLEND_ONE;
		m_renderStates[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
		m_renderStates[D3DRS_CULLMODE] = D3DCULL_CCW;
		m_renderStates[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
		m_renderStates[D3DRS_ALPHAREF] = 0;
		m_renderStates[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
		m_renderStates[D3DRS_ALPHABLENDENABLE] = FALSE;
		m_renderStates[D3DRS_FOGENABLE] = FALSE;
		m_renderStates[D3DRS_STENCILENABLE] = FALSE;
		m_renderStates[D3DRS_STENCILFAIL] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
		m_renderStates[D3DRS_STENCILMASK] = 0xFFFFFFFFu;
		m_renderStates[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFFu;
		m_renderStates[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFFu;
		m_renderStates[D3DRS_CLIPPING] = TRUE;
		m_renderStates[D3DRS_LIGHTING] = TRUE;
		m_renderStates[D3DRS_MULTISAMPLEANTIALIAS] = TRUE;
		m_renderStates[D3DRS_MULTISAMPLEMASK] = 0xFFFFFFFFu;
		m_renderStates[D3DRS_COLORWRITEENABLE] = 0x0Fu;
		m_renderStates[D3DRS_COLORWRITEENABLE1] = 0x0Fu;
		m_renderStates[D3DRS_COLORWRITEENABLE2] = 0x0Fu;
		m_renderStates[D3DRS_COLORWRITEENABLE3] = 0x0Fu;
		m_renderStates[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
		m_renderStates[D3DRS_SCISSORTESTENABLE] = FALSE;
		m_renderStates[D3DRS_CCW_STENCILFAIL] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_CCW_STENCILZFAIL] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_CCW_STENCILPASS] = D3DSTENCILOP_KEEP;
		m_renderStates[D3DRS_CCW_STENCILFUNC] = D3DCMP_ALWAYS;
		m_renderStates[D3DRS_BLENDFACTOR] = 0xFFFFFFFFu;
		m_renderStates[D3DRS_SEPARATEALPHABLENDENABLE] = FALSE;
		m_renderStates[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;
		m_renderStates[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
		m_renderStates[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;

		std::memset(m_samplers, 0, sizeof(m_samplers));
		for (UINT s = 0; s < kMaxSamplers; ++s)
		{
			m_samplers[s][D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
			m_samplers[s][D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
			m_samplers[s][D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
			m_samplers[s][D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
			m_samplers[s][D3DSAMP_MINFILTER] = D3DTEXF_POINT;
			m_samplers[s][D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
			m_samplers[s][D3DSAMP_MAXANISOTROPY] = 1;
		}

		std::memset(m_tss, 0, sizeof(m_tss));
		for (UINT s = 0; s < kMaxTextureStages; ++s)
		{
			m_tss[s][D3DTSS_COLOROP] = s == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
			m_tss[s][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
			m_tss[s][D3DTSS_COLORARG2] = D3DTA_CURRENT;
			m_tss[s][D3DTSS_COLORARG0] = D3DTA_CURRENT;
			m_tss[s][D3DTSS_ALPHAOP] = s == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
			m_tss[s][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
			m_tss[s][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
			m_tss[s][D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
			m_tss[s][D3DTSS_RESULTARG] = D3DTA_CURRENT;
			m_tss[s][D3DTSS_TEXCOORDINDEX] = s;
		}

		m_transforms.clear();
		m_transforms[D3DTS_WORLD] = IdentityMatrix();
		m_transforms[D3DTS_VIEW] = IdentityMatrix();
		m_transforms[D3DTS_PROJECTION] = IdentityMatrix();
		std::memset(m_vsConstF, 0, sizeof(m_vsConstF));
		std::memset(m_psConstF, 0, sizeof(m_psConstF));
		std::memset(m_vsConstI, 0, sizeof(m_vsConstI));
		std::memset(m_psConstI, 0, sizeof(m_psConstI));
		std::memset(m_vsConstB, 0, sizeof(m_vsConstB));
		std::memset(m_psConstB, 0, sizeof(m_psConstB));
	}

	volatile LONG m_refs = 1;
	ComRef<FrontEndD3D9> m_d3d9;
	UINT m_adapter = 0;
	D3DDEVTYPE m_deviceType = D3DDEVTYPE_HAL;
	HWND m_focusWindow = nullptr;
	DWORD m_behaviorFlags = 0;
	D3DPRESENT_PARAMETERS m_presentParams = {};
	ComRef<FrontEndSwapChain9> m_swapChain;
	ComRef<FrontEndSurface9> m_backBuffer;
	ComRef<FrontEndSurface9> m_autoDepth;
	ComRef<IDirect3DSurface9> m_renderTargets[kMaxRts];
	ComRef<IDirect3DSurface9> m_depthStencil;
	D3DVIEWPORT9 m_viewport = {};
	RECT m_scissor = {};
	D3DMATERIAL9 m_material = {};
	DWORD m_renderStates[kMaxRenderStates] = {};
	DWORD m_samplers[kMaxSamplers][kMaxSamplerStates] = {};
	DWORD m_tss[kMaxTextureStages][kMaxTssStates] = {};
	std::map<D3DTRANSFORMSTATETYPE, D3DMATRIX> m_transforms;
	ComRef<IDirect3DBaseTexture9> m_textures[kMaxSamplers];
	Stream m_streams[kMaxStreams];
	ComRef<IDirect3DIndexBuffer9> m_indices;
	DWORD m_fvf = 0;
	ComRef<IDirect3DVertexDeclaration9> m_decl;
	ComRef<IDirect3DVertexShader9> m_vs;
	ComRef<IDirect3DPixelShader9> m_ps;
	float m_vsConstF[kMaxVsConstF * 4] = {};
	float m_psConstF[kMaxPsConstF * 4] = {};
	int m_vsConstI[kMaxConstI * 4] = {};
	int m_psConstI[kMaxConstI * 4] = {};
	BOOL m_vsConstB[kMaxConstB] = {};
	BOOL m_psConstB[kMaxConstB] = {};
	ComRef<FrontEndStateBlock9> m_recording;
};

class FrontEndD3D9 final : public IDirect3D9
{
public:
	explicit FrontEndD3D9(ID3D12Device* d3d12Device) : m_d3d12(d3d12Device)
	{
		RegisterVTable(this, 17);
		BuildModes();
		BuildCaps();
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (ppv == nullptr) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3D9))
		{
			*ppv = static_cast<IDirect3D9*>(this);
			AddRef();
			return S_OK;
		}
		*ppv = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
	ULONG STDMETHODCALLTYPE Release() override { const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_refs)); if (r == 0) delete this; return r; }

	HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void*) override { return D3D_OK; }
	UINT STDMETHODCALLTYPE GetAdapterCount() override { return 1; }

	HRESULT STDMETHODCALLTYPE GetAdapterIdentifier(UINT Adapter, DWORD, D3DADAPTER_IDENTIFIER9* pIdentifier) override
	{
		if (Adapter != 0 || pIdentifier == nullptr) return D3DERR_INVALIDCALL;
		std::memset(pIdentifier, 0, sizeof(*pIdentifier));
		strcpy_s(pIdentifier->Driver, "d3d12.dll");
		strcpy_s(pIdentifier->Description, "UNI2-IM Direct3D 12");
		strcpy_s(pIdentifier->DeviceName, "\\\\.\\DISPLAY1");
		return D3D_OK;
	}

	UINT STDMETHODCALLTYPE GetAdapterModeCount(UINT Adapter, D3DFORMAT Format) override
	{
		if (Adapter != 0 || (Format != D3DFMT_X8R8G8B8 && Format != D3DFMT_A8R8G8B8))
			return 0;
		return static_cast<UINT>(m_modes.size());
	}

	HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE* pMode) override
	{
		if (Adapter != 0 || pMode == nullptr || (Format != D3DFMT_X8R8G8B8 && Format != D3DFMT_A8R8G8B8) ||
			Mode >= m_modes.size())
		{
			return D3DERR_INVALIDCALL;
		}
		*pMode = m_modes[Mode];
		pMode->Format = Format;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE* pMode) override
	{
		if (Adapter != 0 || pMode == nullptr) return D3DERR_INVALIDCALL;
		DEVMODEA dm = {};
		dm.dmSize = sizeof(dm);
		if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm))
		{
			pMode->Width = dm.dmPelsWidth;
			pMode->Height = dm.dmPelsHeight;
			pMode->RefreshRate = dm.dmDisplayFrequency;
			pMode->Format = D3DFMT_X8R8G8B8;
			return D3D_OK;
		}
		pMode->Width = 1920;
		pMode->Height = 1080;
		pMode->RefreshRate = 60;
		pMode->Format = D3DFMT_X8R8G8B8;
		return D3D_OK;
	}

	HRESULT STDMETHODCALLTYPE CheckDeviceType(UINT Adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, BOOL) override
	{
		return Adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
	}

	HRESULT STDMETHODCALLTYPE CheckDeviceFormat(UINT Adapter, D3DDEVTYPE, D3DFORMAT, DWORD Usage, D3DRESOURCETYPE,
		D3DFORMAT CheckFormat) override
	{
		if (Adapter != 0) return D3DERR_INVALIDCALL;
		if ((Usage & D3DUSAGE_DEPTHSTENCIL) != 0)
		{
			return (CheckFormat == D3DFMT_D16 || CheckFormat == D3DFMT_D24S8 || CheckFormat == D3DFMT_D24X8 ||
				CheckFormat == D3DFMT_D32 || CheckFormat == D3DFMT_D32F_LOCKABLE) ? D3D_OK : D3DERR_NOTAVAILABLE;
		}
		if ((Usage & D3DUSAGE_RENDERTARGET) != 0)
		{
			switch (CheckFormat)
			{
			case D3DFMT_A8R8G8B8:
			case D3DFMT_X8R8G8B8:
			case D3DFMT_A8B8G8R8:
			case D3DFMT_X8B8G8R8:
			case D3DFMT_A4R4G4B4:
			case D3DFMT_R5G6B5:
			case D3DFMT_A1R5G5B5:
			case D3DFMT_A2R10G10B10:
			case D3DFMT_A16B16G16R16F:
			case D3DFMT_A32B32G32R32F:
			case D3DFMT_R16F:
			case D3DFMT_G16R16F:
			case D3DFMT_R32F:
			case D3DFMT_G32R32F:
				return D3D_OK;
			default:
				return D3DERR_NOTAVAILABLE;
			}
		}
		switch (CheckFormat)
		{
		case D3DFMT_A8R8G8B8:
		case D3DFMT_X8R8G8B8:
		case D3DFMT_A8B8G8R8:
		case D3DFMT_X8B8G8R8:
		case D3DFMT_R8G8B8:
		case D3DFMT_A4R4G4B4:
		case D3DFMT_X4R4G4B4:
		case D3DFMT_R5G6B5:
		case D3DFMT_A1R5G5B5:
		case D3DFMT_X1R5G5B5:
		case D3DFMT_A2R10G10B10:
		case D3DFMT_A8:
		case D3DFMT_L8:
		case D3DFMT_A8L8:
		case D3DFMT_L16:
		case D3DFMT_R16F:
		case D3DFMT_G16R16F:
		case D3DFMT_A16B16G16R16F:
		case D3DFMT_R32F:
		case D3DFMT_G32R32F:
		case D3DFMT_A32B32G32R32F:
		case D3DFMT_YUY2:
		case D3DFMT_UYVY:
		case kDxt1:
		case kDxt2:
		case kDxt3:
		case kDxt4:
		case kDxt5:
			return D3D_OK;
		default:
			return D3DERR_NOTAVAILABLE;
		}
	}

	HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(UINT Adapter, D3DDEVTYPE, D3DFORMAT, BOOL,
		D3DMULTISAMPLE_TYPE MultiSampleType, DWORD* pQualityLevels) override
	{
		if (Adapter != 0) return D3DERR_INVALIDCALL;
		if (MultiSampleType == D3DMULTISAMPLE_NONE || MultiSampleType == D3DMULTISAMPLE_2_SAMPLES ||
			MultiSampleType == D3DMULTISAMPLE_4_SAMPLES)
		{
			if (pQualityLevels != nullptr) *pQualityLevels = 1;
			return D3D_OK;
		}
		return D3DERR_NOTAVAILABLE;
	}

	HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(UINT Adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) override
	{
		return Adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
	}

	HRESULT STDMETHODCALLTYPE CheckDeviceFormatConversion(UINT Adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT) override
	{
		return Adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
	}

	HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT Adapter, D3DDEVTYPE, D3DCAPS9* pCaps) override
	{
		if (Adapter != 0 || pCaps == nullptr) return D3DERR_INVALIDCALL;
		*pCaps = m_caps;
		return D3D_OK;
	}

	HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT Adapter) override
	{
		if (Adapter != 0) return nullptr;
		const POINT origin = { 0, 0 };
		return MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
	}

	__declspec(noinline) HRESULT STDMETHODCALLTYPE CreateDevice(UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow,
		DWORD BehaviorFlags, D3DPRESENT_PARAMETERS* pPresentationParameters, IDirect3DDevice9** ppReturnedDeviceInterface) override
	{
		g_hookAnchor = 0x3001;
		if (Adapter != 0 || pPresentationParameters == nullptr || ppReturnedDeviceInterface == nullptr)
			return D3DERR_INVALIDCALL;

		try
		{
			auto* device = new FrontEndDevice9(this, Adapter, DeviceType, hFocusWindow, BehaviorFlags, *pPresentationParameters);
			*pPresentationParameters = device->PresentParams();
			*ppReturnedDeviceInterface = device;
			return D3D_OK;
		}
		catch (const std::bad_alloc&)
		{
			*ppReturnedDeviceInterface = nullptr;
			return E_OUTOFMEMORY;
		}
	}

private:
	void BuildModes()
	{
		DEVMODEA dm = {};
		dm.dmSize = sizeof(dm);
		for (DWORD i = 0; EnumDisplaySettingsA(nullptr, i, &dm); ++i)
		{
			if (dm.dmBitsPerPel != 32)
				continue;

			D3DDISPLAYMODE mode = { dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, D3DFMT_X8R8G8B8 };
			bool duplicate = false;
			for (const D3DDISPLAYMODE& existing : m_modes)
			{
				if (existing.Width == mode.Width && existing.Height == mode.Height && existing.RefreshRate == mode.RefreshRate)
				{
					duplicate = true;
					break;
				}
			}
			if (!duplicate)
				m_modes.push_back(mode);
		}
		if (m_modes.empty())
			m_modes.push_back({ 1280, 720, 60, D3DFMT_X8R8G8B8 });
	}

	void BuildCaps()
	{
		std::memset(&m_caps, 0, sizeof(m_caps));
		m_caps.DeviceType = D3DDEVTYPE_HAL;
		m_caps.AdapterOrdinal = 0;
		m_caps.Caps2 = D3DCAPS2_FULLSCREENGAMMA | D3DCAPS2_DYNAMICTEXTURES;
		m_caps.PresentationIntervals = D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_DEFAULT;
		m_caps.DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
			D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX |
			D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_PUREDEVICE | D3DDEVCAPS_HWRASTERIZATION;
		m_caps.PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW |
			D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_SEPARATEALPHABLEND |
			D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS;
		m_caps.RasterCaps = D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS |
			D3DPRASTERCAPS_DEPTHBIAS | D3DPRASTERCAPS_MIPMAPLODBIAS;
		m_caps.ZCmpCaps = 0xFF;
		m_caps.SrcBlendCaps = 0x3FFF;
		m_caps.DestBlendCaps = 0x3FFF;
		m_caps.AlphaCmpCaps = 0xFF;
		m_caps.ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND;
		m_caps.TextureCaps = D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_MIPMAP |
			D3DPTEXTURECAPS_NONPOW2CONDITIONAL;
		m_caps.TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MIPFPOINT |
			D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
		m_caps.TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
			D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV;
		m_caps.LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP;
		m_caps.MaxTextureWidth = 8192;
		m_caps.MaxTextureHeight = 8192;
		m_caps.MaxVolumeExtent = 0;
		m_caps.MaxTextureRepeat = 8192;
		m_caps.MaxTextureAspectRatio = 8192;
		m_caps.MaxAnisotropy = 16;
		m_caps.StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE |
			D3DSTENCILCAPS_INCRSAT | D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT |
			D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR | D3DSTENCILCAPS_TWOSIDED;
		m_caps.FVFCaps = 8 | D3DFVFCAPS_TEXCOORDCOUNTMASK;
		m_caps.TextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
			D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X | D3DTEXOPCAPS_MODULATE4X | D3DTEXOPCAPS_ADD |
			D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_BLENDDIFFUSEALPHA |
			D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA | D3DTEXOPCAPS_LERP;
		m_caps.MaxTextureBlendStages = 8;
		m_caps.MaxSimultaneousTextures = 8;
		m_caps.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 |
			D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
		m_caps.MaxActiveLights = 8;
		m_caps.MaxUserClipPlanes = 6;
		m_caps.MaxVertexBlendMatrices = 4;
		m_caps.MaxVertexBlendMatrixIndex = 8;
		m_caps.MaxPrimitiveCount = 0x00FFFFFF;
		m_caps.MaxVertexIndex = 0x00FFFFFF;
		m_caps.MaxStreams = kMaxStreams;
		m_caps.MaxStreamStride = 256;
		m_caps.VertexShaderVersion = D3DVS_VERSION(3, 0);
		m_caps.MaxVertexShaderConst = kMaxVsConstF;
		m_caps.PixelShaderVersion = D3DPS_VERSION(3, 0);
		m_caps.PixelShader1xMaxValue = 65504.0f;
		m_caps.DevCaps2 = D3DDEVCAPS2_STREAMOFFSET;
		m_caps.DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N |
			D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
		m_caps.StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
			D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
		m_caps.NumSimultaneousRTs = kMaxRts;
		m_caps.VS20Caps = { D3DVS20CAPS_PREDICATION, 24, 32, 4 };
		m_caps.PS20Caps = { D3DPS20CAPS_ARBITRARYSWIZZLE | D3DPS20CAPS_GRADIENTINSTRUCTIONS | D3DPS20CAPS_PREDICATION |
			D3DPS20CAPS_NODEPENDENTREADLIMIT | D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT, 24, 32, 4, 512 };
		m_caps.MaxVShaderInstructionsExecuted = 65535;
		m_caps.MaxPShaderInstructionsExecuted = 65535;
		m_caps.MaxVertexShader30InstructionSlots = 32768;
		m_caps.MaxPixelShader30InstructionSlots = 32768;
	}

	volatile LONG m_refs = 1;
	ID3D12Device* m_d3d12 = nullptr;
	std::vector<D3DDISPLAYMODE> m_modes;
	D3DCAPS9 m_caps = {};
};

FrontEndDevice9::FrontEndDevice9(FrontEndD3D9* d3d9, UINT adapter, D3DDEVTYPE deviceType, HWND focusWindow,
	DWORD behaviorFlags, const D3DPRESENT_PARAMETERS& params)
	: m_d3d9(ComRef<FrontEndD3D9>::Share(d3d9)), m_adapter(adapter), m_deviceType(deviceType),
	  m_focusWindow(focusWindow), m_behaviorFlags(behaviorFlags)
{
	RegisterVTable(this, 119);
	*m_swapChain.Out() = new FrontEndSwapChain9(this);
	InitTargets(params);
	WindowPlacement::Apply(m_presentParams.hDeviceWindow, m_presentParams);
	InitDefaultState();
}

HRESULT STDMETHODCALLTYPE FrontEndDevice9::GetDirect3D(IDirect3D9** ppD3D9)
{
	if (ppD3D9 == nullptr || !m_d3d9) return D3DERR_INVALIDCALL;
	m_d3d9->AddRef();
	*ppD3D9 = m_d3d9.Get();
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndDevice9::GetDeviceCaps(D3DCAPS9* pCaps)
{
	return m_d3d9 ? m_d3d9->GetDeviceCaps(m_adapter, m_deviceType, pCaps) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontEndDevice9::GetDisplayMode(UINT, D3DDISPLAYMODE* pMode)
{
	return m_d3d9 ? m_d3d9->GetAdapterDisplayMode(m_adapter, pMode) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontEndSurface9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndTexture9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndVertexBuffer9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndIndexBuffer9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndVertexDecl9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndVertexShader9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndPixelShader9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndSwapChain9::Present(CONST RECT* pSourceRect, CONST RECT* pDestRect,
	HWND hDestWindowOverride, CONST RGNDATA* pDirtyRegion, DWORD)
{
	g_hookAnchor = 0x1020;
	return m_device != nullptr ? m_device->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontEndSwapChain9::GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9** ppBackBuffer)
{
	return m_device != nullptr ? m_device->GetBackBuffer(0, iBackBuffer, Type, ppBackBuffer) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontEndSwapChain9::GetDisplayMode(D3DDISPLAYMODE* pMode)
{
	return m_device != nullptr ? m_device->GetDisplayMode(0, pMode) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontEndSwapChain9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndSwapChain9::GetPresentParameters(D3DPRESENT_PARAMETERS* pPresentationParameters)
{
	if (pPresentationParameters == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	*pPresentationParameters = m_device->PresentParams();
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndStateBlock9::GetDevice(IDirect3DDevice9** ppDevice)
{
	if (ppDevice == nullptr || m_device == nullptr) return D3DERR_INVALIDCALL;
	m_device->AddRef();
	*ppDevice = m_device;
	return D3D_OK;
}

void FrontEndStateBlock9::CaptureAll(D3DSTATEBLOCKTYPE type)
{
	if (m_device == nullptr)
		return;

	const bool all = type == D3DSBT_ALL;
	const bool pixel = all || type == D3DSBT_PIXELSTATE;
	const bool vertex = all || type == D3DSBT_VERTEXSTATE;

	for (UINT rs = 0; rs < kMaxRenderStates; ++rs)
	{
		rsHas[rs] = true;
		m_device->GetRenderState(static_cast<D3DRENDERSTATETYPE>(rs), &rsValues[rs]);
	}

	if (pixel)
	{
		for (DWORD s = 0; s < kMaxSamplers; ++s)
		{
			for (DWORD t = 1; t < kMaxSamplerStates; ++t)
			{
				samplerHas[s][t] = true;
				m_device->GetSamplerState(s, static_cast<D3DSAMPLERSTATETYPE>(t), &samplerValues[s][t]);
			}
		}
		for (DWORD s = 0; s < kMaxTextureStages; ++s)
		{
			for (DWORD t = 1; t < kMaxTssStates; ++t)
			{
				tssHas[s][t] = true;
				m_device->GetTextureStageState(s, static_cast<D3DTEXTURESTAGESTATETYPE>(t), &tssValues[s][t]);
			}
		}

		IDirect3DPixelShader9* currentPs = nullptr;
		m_device->GetPixelShader(&currentPs);
		hasPs = true;
		*ps.Out() = currentPs;

		m_device->GetPixelShaderConstantF(0, psConstF, kMaxPsConstF);
		for (UINT i = 0; i < kMaxPsConstF; ++i)
			psConstFHas[i] = true;
	}

	if (vertex)
	{
		hasFvf = true;
		m_device->GetFVF(&fvf);

		IDirect3DVertexDeclaration9* currentDecl = nullptr;
		m_device->GetVertexDeclaration(&currentDecl);
		hasDecl = true;
		*decl.Out() = currentDecl;

		IDirect3DVertexShader9* currentVs = nullptr;
		m_device->GetVertexShader(&currentVs);
		hasVs = true;
		*vs.Out() = currentVs;

		m_device->GetVertexShaderConstantF(0, vsConstF, kMaxVsConstF);
		for (UINT i = 0; i < kMaxVsConstF; ++i)
			vsConstFHas[i] = true;
	}

	if (all)
	{
		for (DWORD s = 0; s < kMaxSamplers; ++s)
		{
			IDirect3DBaseTexture9* tex = nullptr;
			m_device->GetTexture(s, &tex);
			texHas[s] = true;
			*textures[s].Out() = tex;
		}
		for (UINT s = 0; s < kMaxStreams; ++s)
		{
			IDirect3DVertexBuffer9* vb = nullptr;
			m_device->GetStreamSource(s, &vb, &streamOffset[s], &streamStride[s]);
			streamHas[s] = true;
			*streamVb[s].Out() = vb;
		}
		IDirect3DIndexBuffer9* ib = nullptr;
		m_device->GetIndices(&ib);
		hasIndices = true;
		*indices.Out() = ib;

		hasViewport = true;
		m_device->GetViewport(&viewport);
		hasScissor = true;
		m_device->GetScissorRect(&scissor);
		D3DMATRIX mat = {};
		m_device->GetTransform(D3DTS_WORLD, &mat); RecordTransform(D3DTS_WORLD, mat);
		m_device->GetTransform(D3DTS_VIEW, &mat); RecordTransform(D3DTS_VIEW, mat);
		m_device->GetTransform(D3DTS_PROJECTION, &mat); RecordTransform(D3DTS_PROJECTION, mat);
	}
}

HRESULT STDMETHODCALLTYPE FrontEndStateBlock9::Capture()
{
	if (m_device == nullptr) return D3DERR_INVALIDCALL;

	for (UINT rs = 0; rs < kMaxRenderStates; ++rs)
	{
		if (rsHas[rs])
			m_device->GetRenderState(static_cast<D3DRENDERSTATETYPE>(rs), &rsValues[rs]);
	}
	for (DWORD s = 0; s < kMaxSamplers; ++s)
	{
		for (DWORD t = 1; t < kMaxSamplerStates; ++t)
		{
			if (samplerHas[s][t])
				m_device->GetSamplerState(s, static_cast<D3DSAMPLERSTATETYPE>(t), &samplerValues[s][t]);
		}
		if (texHas[s])
		{
			IDirect3DBaseTexture9* tex = nullptr;
			m_device->GetTexture(s, &tex);
			*textures[s].Out() = tex;
		}
	}
	for (DWORD s = 0; s < kMaxTextureStages; ++s)
	{
		for (DWORD t = 1; t < kMaxTssStates; ++t)
		{
			if (tssHas[s][t])
				m_device->GetTextureStageState(s, static_cast<D3DTEXTURESTAGESTATETYPE>(t), &tssValues[s][t]);
		}
	}
	for (UINT s = 0; s < kMaxStreams; ++s)
	{
		if (streamHas[s])
		{
			IDirect3DVertexBuffer9* vb = nullptr;
			m_device->GetStreamSource(s, &vb, &streamOffset[s], &streamStride[s]);
			*streamVb[s].Out() = vb;
		}
	}
	if (hasIndices)
	{
		IDirect3DIndexBuffer9* ib = nullptr;
		m_device->GetIndices(&ib);
		*indices.Out() = ib;
	}
	for (auto& kv : transforms)
		m_device->GetTransform(kv.first, &kv.second);
	if (hasFvf) m_device->GetFVF(&fvf);
	if (hasDecl) { IDirect3DVertexDeclaration9* d = nullptr; m_device->GetVertexDeclaration(&d); *decl.Out() = d; }
	if (hasVs) { IDirect3DVertexShader9* s = nullptr; m_device->GetVertexShader(&s); *vs.Out() = s; }
	if (hasPs) { IDirect3DPixelShader9* s = nullptr; m_device->GetPixelShader(&s); *ps.Out() = s; }
	if (hasViewport) m_device->GetViewport(&viewport);
	if (hasScissor) m_device->GetScissorRect(&scissor);
	for (UINT i = 0; i < kMaxVsConstF; ++i)
	{
		if (vsConstFHas[i])
			m_device->GetVertexShaderConstantF(i, &vsConstF[i * 4], 1);
	}
	for (UINT i = 0; i < kMaxPsConstF; ++i)
	{
		if (psConstFHas[i])
			m_device->GetPixelShaderConstantF(i, &psConstF[i * 4], 1);
	}
	return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontEndStateBlock9::Apply()
{
	if (m_device == nullptr) return D3DERR_INVALIDCALL;

	for (UINT rs = 0; rs < kMaxRenderStates; ++rs)
	{
		if (rsHas[rs])
			m_device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(rs), rsValues[rs]);
	}
	for (DWORD s = 0; s < kMaxSamplers; ++s)
	{
		for (DWORD t = 1; t < kMaxSamplerStates; ++t)
		{
			if (samplerHas[s][t])
				m_device->SetSamplerState(s, static_cast<D3DSAMPLERSTATETYPE>(t), samplerValues[s][t]);
		}
		if (texHas[s])
			m_device->SetTexture(s, textures[s].Get());
	}
	for (DWORD s = 0; s < kMaxTextureStages; ++s)
	{
		for (DWORD t = 1; t < kMaxTssStates; ++t)
		{
			if (tssHas[s][t])
				m_device->SetTextureStageState(s, static_cast<D3DTEXTURESTAGESTATETYPE>(t), tssValues[s][t]);
		}
	}
	for (UINT s = 0; s < kMaxStreams; ++s)
	{
		if (streamHas[s])
			m_device->SetStreamSource(s, streamVb[s].Get(), streamOffset[s], streamStride[s]);
	}
	if (hasIndices) m_device->SetIndices(indices.Get());
	for (const auto& kv : transforms)
		m_device->SetTransform(kv.first, &kv.second);
	if (hasDecl && decl)
		m_device->SetVertexDeclaration(decl.Get());
	else if (hasFvf && fvf != 0)
		m_device->SetFVF(fvf);
	else
	{
		if (hasDecl) m_device->SetVertexDeclaration(nullptr);
		if (hasFvf) m_device->SetFVF(0);
	}
	if (hasVs) m_device->SetVertexShader(vs.Get());
	if (hasPs) m_device->SetPixelShader(ps.Get());
	if (hasViewport) m_device->SetViewport(&viewport);
	if (hasScissor) m_device->SetScissorRect(&scissor);
	for (UINT i = 0; i < kMaxVsConstF; ++i)
	{
		if (vsConstFHas[i])
			m_device->SetVertexShaderConstantF(i, &vsConstF[i * 4], 1);
	}
	for (UINT i = 0; i < kMaxPsConstF; ++i)
	{
		if (psConstFHas[i])
			m_device->SetPixelShaderConstantF(i, &psConstF[i * 4], 1);
	}
	return D3D_OK;
}

}

IDirect3D9* CreateFrontEnd(ID3D12Device* d3d12Device)
{
	if (d3d12Device == nullptr)
		return nullptr;

	try
	{
		return new FrontEndD3D9(d3d12Device);
	}
	catch (const std::bad_alloc&)
	{
		return nullptr;
	}
}

bool OwnsVTableEntry(const void* address)
{
	if (address == nullptr)
		return false;

	bool owned = false;
	AcquireSRWLockShared(&g_vtableLock);
	for (const VTableSpan& span : g_vtables)
	{
		for (size_t i = 0; i < span.count; ++i)
		{
			if (span.entries[i] == address)
			{
				owned = true;
				break;
			}
		}
		if (owned)
			break;
	}
	ReleaseSRWLockShared(&g_vtableLock);
	return owned;
}

UINT PopulatedMipLevels(IDirect3DTexture9* texture)
{
	if (texture == nullptr)
		return 0;

	void* const* const vtable = *reinterpret_cast<void* const* const*>(texture);
	if (vtable != nullptr && OwnsVTableEntry(vtable[0]))
		return static_cast<FrontEndTexture9*>(texture)->PopulatedMipLevels();

	return texture->GetLevelCount();
}

}
