#include "D3D9/Device/RenderTargetPool.h"

#include "Core/Boot/Compat.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "D3D9/Device/D3D9On12.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <cstdio>
#include <new>

namespace {

constexpr GUID kPoolNoticeKey = { 0x7b3e1194, 0x5c82, 0x4a7d, { 0x91, 0x2e, 0x6f, 0x30, 0xa8, 0x15, 0x4c, 0x09 } };

constexpr int kReleaseIndex = 2;
constexpr int kMaxReleaseImplementations = 6;
constexpr int kMaxTracked = 48;
constexpr int kMaxPooled = 24;
constexpr UINT kMinPoolWidth = 512;
constexpr UINT kMinPoolHeight = 256;

enum ResourceKind : uint8_t
{
	Kind_Texture = 0,
	Kind_RenderTarget = 1,
	Kind_DepthStencil = 2,
};

struct Key
{
	ResourceKind kind;
	IDirect3DDevice9* device;
	UINT width;
	UINT height;
	UINT levels;
	DWORD usage;
	D3DFORMAT format;
	D3DMULTISAMPLE_TYPE multisample;
	DWORD quality;
	BOOL flag;

	bool operator==(const Key& other) const
	{
		return kind == other.kind && device == other.device && width == other.width && height == other.height &&
			levels == other.levels && usage == other.usage && format == other.format &&
			multisample == other.multisample && quality == other.quality && flag == other.flag;
	}
};

struct TrackedEntry
{
	IUnknown* object;
	Key key;
	bool inPool;
};

using Release_t = ULONG(STDMETHODCALLTYPE*)(IUnknown*);

GameHook<Release_t> g_releaseHooks[kMaxReleaseImplementations] = {
	GameHook<Release_t>("D3D9Resource::Release"),
	GameHook<Release_t>("D3D9Resource::Release"),
	GameHook<Release_t>("D3D9Resource::Release"),
	GameHook<Release_t>("D3D9Resource::Release"),
	GameHook<Release_t>("D3D9Resource::Release"),
	GameHook<Release_t>("D3D9Resource::Release"),
};

SRWLOCK g_lock = SRWLOCK_INIT;
TrackedEntry g_tracked[kMaxTracked] = {};
int g_trackedCount = 0;
int g_pooledCount = 0;
volatile LONG g_draining = 0;
volatile LONG g_reused = 0;
volatile LONG g_stored = 0;
char g_status[160] = "on: 0 reused, 0 pooled";

bool Enabled()
{
	return g_modVals.renderTargetPool && !Compat::SafeMode() && !D3D9On12::IsNative();
}

int FindLocked(const IUnknown* object)
{
	for (int i = 0; i < g_trackedCount; ++i)
	{
		if (g_tracked[i].object == object)
			return i;
	}

	return -1;
}

void RemoveLocked(int index)
{
	if (index < 0 || index >= g_trackedCount)
		return;

	if (g_tracked[index].inPool)
		--g_pooledCount;

	g_tracked[index] = g_tracked[--g_trackedCount];
}

void Forget(const IUnknown* object)
{
	if (object == nullptr)
		return;

	AcquireSRWLockExclusive(&g_lock);
	const int index = FindLocked(object);
	if (index >= 0)
		RemoveLocked(index);
	ReleaseSRWLockExclusive(&g_lock);
}

class DestroyNotice final : public IUnknown
{
public:
	static bool Attach(IDirect3DResource9* resource)
	{
		DestroyNotice* const notice = new (std::nothrow) DestroyNotice(resource);
		if (notice == nullptr)
			return false;

		const HRESULT result = resource->SetPrivateData(kPoolNoticeKey, static_cast<IUnknown*>(notice),
			sizeof(IUnknown*), D3DSPD_IUNKNOWN);

		if (FAILED(result))
			notice->m_owner = nullptr;

		notice->Release();
		return SUCCEEDED(result);
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
	{
		if (out == nullptr)
			return E_POINTER;

		*out = nullptr;
		if (!IsEqualIID(id, IID_IUnknown))
			return E_NOINTERFACE;

		*out = static_cast<IUnknown*>(this);
		AddRef();
		return S_OK;
	}

	ULONG STDMETHODCALLTYPE AddRef() override
	{
		return static_cast<ULONG>(InterlockedIncrement(&m_refs));
	}

	ULONG STDMETHODCALLTYPE Release() override
	{
		const LONG remaining = InterlockedDecrement(&m_refs);
		if (remaining != 0)
			return static_cast<ULONG>(remaining);

		Forget(m_owner);
		delete this;
		return 0;
	}

private:
	explicit DestroyNotice(const IUnknown* owner) : m_owner(owner) {}
	~DestroyNotice() = default;

	const IUnknown* m_owner;
	LONG m_refs = 1;
};

template <int Slot>
ULONG STDMETHODCALLTYPE HookedRelease(IUnknown* object)
{
	const Release_t original = g_releaseHooks[Slot].Original();

	if (object == nullptr || InterlockedCompareExchange(&g_draining, 0, 0) != 0 || !Enabled())
		return original(object);

	bool tracked = false;
	AcquireSRWLockShared(&g_lock);
	if (g_trackedCount > 0)
	{
		const int index = FindLocked(object);
		tracked = index >= 0 && !g_tracked[index].inPool;
	}
	ReleaseSRWLockShared(&g_lock);

	if (!tracked)
		return original(object);

	// Bump refcount before releasing to detect the final reference without destroying the object.
	const ULONG bumped = object->AddRef();

	if (bumped > 2)
	{
		original(object);
		return original(object);
	}

	original(object);

	bool recycle = false;
	AcquireSRWLockExclusive(&g_lock);
	const int index = FindLocked(object);
	if (index >= 0 && !g_tracked[index].inPool)
	{
		if (InterlockedCompareExchange(&g_draining, 0, 0) == 0 && Enabled() && g_pooledCount < kMaxPooled)
		{
			g_tracked[index].inPool = true;
			++g_pooledCount;
			recycle = true;
		}
		else
		{
			RemoveLocked(index);
		}
	}
	ReleaseSRWLockExclusive(&g_lock);

	if (recycle)
	{
		InterlockedIncrement(&g_stored);
		return 0;
	}

	return original(object);
}

constexpr Release_t kReleaseDetours[kMaxReleaseImplementations] = {
	&HookedRelease<0>, &HookedRelease<1>, &HookedRelease<2>,
	&HookedRelease<3>, &HookedRelease<4>, &HookedRelease<5>,
};

bool WatchRelease(IUnknown* object)
{
	if (object == nullptr)
		return false;

	void** const vtable = *reinterpret_cast<void***>(object);
	void* const target = vtable[kReleaseIndex];

	if (target == nullptr)
		return false;

	for (int i = 0; i < kMaxReleaseImplementations; ++i)
	{
		if (g_releaseHooks[i].IsLive() && g_releaseHooks[i].Target() == target)
			return true;
	}

	for (int i = 0; i < kMaxReleaseImplementations; ++i)
	{
		if (g_releaseHooks[i].IsLive())
			continue;

		if (g_releaseHooks[i].Install(target, kReleaseDetours[i]))
			return true;

		LOG("RenderTargetPool: could not hook Release at 0x%p", target);
		return false;
	}

	return false;
}

IUnknown* PopFromPool(const Key& key)
{
	AcquireSRWLockExclusive(&g_lock);
	for (int i = 0; i < g_trackedCount; ++i)
	{
		if (g_tracked[i].inPool && g_tracked[i].key == key)
		{
			g_tracked[i].inPool = false;
			--g_pooledCount;
			IUnknown* const found = g_tracked[i].object;
			ReleaseSRWLockExclusive(&g_lock);
			InterlockedIncrement(&g_reused);
			return found;
		}
	}
	ReleaseSRWLockExclusive(&g_lock);
	return nullptr;
}

void TrackCreated(IDirect3DResource9* resource, const Key& key)
{
	if (resource == nullptr || !WatchRelease(resource) || !DestroyNotice::Attach(resource))
		return;

	AcquireSRWLockExclusive(&g_lock);
	if (FindLocked(resource) < 0 && g_trackedCount < kMaxTracked)
		g_tracked[g_trackedCount++] = { resource, key, false };
	ReleaseSRWLockExclusive(&g_lock);
}

bool PoolableSize(UINT width, UINT height)
{
	return width >= kMinPoolWidth && height >= kMinPoolHeight;
}

}

HRESULT RenderTargetPool::AcquireTexture(CreateTexture_t original, IDirect3DDevice9* device, UINT width, UINT height,
	UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9** texture, HANDLE* shared)
{
	const bool poolable = Enabled() && texture != nullptr && shared == nullptr &&
		(usage & D3DUSAGE_RENDERTARGET) != 0 && pool == D3DPOOL_DEFAULT && levels == 1 &&
		PoolableSize(width, height);

	const Key key = { Kind_Texture, device, width, height, levels, usage, format, D3DMULTISAMPLE_NONE, 0, FALSE };

	if (poolable)
	{
		if (IUnknown* const recycled = PopFromPool(key))
		{
			*texture = static_cast<IDirect3DTexture9*>(recycled);
			return D3D_OK;
		}
	}

	const HRESULT result = original(device, width, height, levels, usage, format, pool, texture, shared);

	if (poolable && SUCCEEDED(result) && *texture != nullptr)
		TrackCreated(*texture, key);

	return result;
}

HRESULT RenderTargetPool::AcquireRenderTarget(CreateSurface_t original, IDirect3DDevice9* device, UINT width,
	UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL lockable,
	IDirect3DSurface9** surface, HANDLE* shared)
{
	const bool poolable = Enabled() && surface != nullptr && shared == nullptr && PoolableSize(width, height);
	const Key key = { Kind_RenderTarget, device, width, height, 0, 0, format, multisample, quality, lockable };

	if (poolable)
	{
		if (IUnknown* const recycled = PopFromPool(key))
		{
			*surface = static_cast<IDirect3DSurface9*>(recycled);
			return D3D_OK;
		}
	}

	const HRESULT result = original(device, width, height, format, multisample, quality, lockable, surface, shared);

	if (poolable && SUCCEEDED(result) && *surface != nullptr)
		TrackCreated(*surface, key);

	return result;
}

HRESULT RenderTargetPool::AcquireDepthStencil(CreateSurface_t original, IDirect3DDevice9* device, UINT width,
	UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL discard,
	IDirect3DSurface9** surface, HANDLE* shared)
{
	const bool poolable = Enabled() && surface != nullptr && shared == nullptr && PoolableSize(width, height);
	const Key key = { Kind_DepthStencil, device, width, height, 0, 0, format, multisample, quality, discard };

	if (poolable)
	{
		if (IUnknown* const recycled = PopFromPool(key))
		{
			*surface = static_cast<IDirect3DSurface9*>(recycled);
			return D3D_OK;
		}
	}

	const HRESULT result = original(device, width, height, format, multisample, quality, discard, surface, shared);

	if (poolable && SUCCEEDED(result) && *surface != nullptr)
		TrackCreated(*surface, key);

	return result;
}

void RenderTargetPool::Attach(IDirect3DDevice9* device)
{
	if (device == nullptr || Compat::SafeMode() || D3D9On12::IsNative())
		return;

	IDirect3DTexture9* probeTexture = nullptr;
	if (SUCCEEDED(device->CreateTexture(1, 1, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
			&probeTexture, nullptr)) && probeTexture != nullptr)
	{
		WatchRelease(probeTexture);
		probeTexture->Release();
	}

	IDirect3DSurface9* probeRt = nullptr;
	if (SUCCEEDED(device->CreateRenderTarget(1, 1, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE,
			&probeRt, nullptr)) && probeRt != nullptr)
	{
		WatchRelease(probeRt);
		probeRt->Release();
	}

	IDirect3DSurface9* probeDs = nullptr;
	if (SUCCEEDED(device->CreateDepthStencilSurface(1, 1, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE,
			&probeDs, nullptr)) && probeDs != nullptr)
	{
		WatchRelease(probeDs);
		probeDs->Release();
	}
}

void RenderTargetPool::Flush()
{
	InterlockedExchange(&g_draining, 1);

	IUnknown* toRelease[kMaxTracked] = {};
	int releaseCount = 0;

	AcquireSRWLockExclusive(&g_lock);
	for (int i = 0; i < g_trackedCount; ++i)
	{
		if (g_tracked[i].inPool && g_tracked[i].object != nullptr)
		{
			toRelease[releaseCount++] = g_tracked[i].object;
			RemoveLocked(i);
			--i;
		}
	}
	ReleaseSRWLockExclusive(&g_lock);

	for (int i = 0; i < releaseCount; ++i)
		toRelease[i]->Release();

	InterlockedExchange(&g_draining, 0);
}

void RenderTargetPool::OnDeviceLost()
{
	InterlockedExchange(&g_draining, 1);

	IUnknown* toRelease[kMaxTracked] = {};
	int releaseCount = 0;

	AcquireSRWLockExclusive(&g_lock);
	for (int i = 0; i < g_trackedCount; ++i)
	{
		if (g_tracked[i].inPool && g_tracked[i].object != nullptr)
			toRelease[releaseCount++] = g_tracked[i].object;
	}
	g_trackedCount = 0;
	g_pooledCount = 0;
	ReleaseSRWLockExclusive(&g_lock);

	for (int i = 0; i < releaseCount; ++i)
		toRelease[i]->Release();

	InterlockedExchange(&g_draining, 0);

	if (releaseCount > 0)
		LOG("RenderTargetPool: released %d pooled target(s) before device reset", releaseCount);
}

int RenderTargetPool::HeldCount()
{
	AcquireSRWLockShared(&g_lock);
	const int count = g_pooledCount;
	ReleaseSRWLockShared(&g_lock);
	return count;
}

const char* RenderTargetPool::StatusText()
{
	sprintf_s(g_status, "%s: %ld reused, %d pooled", Enabled() ? "on" : "off",
		static_cast<long>(g_reused), HeldCount());
	return g_status;
}
