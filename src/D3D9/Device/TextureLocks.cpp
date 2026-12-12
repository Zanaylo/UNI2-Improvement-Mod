#include "D3D9/Device/TextureLocks.h"

#include "Core/Profiler.h"
#include "Core/logger.h"
#include "Hooks/GameHook.h"

#include <Windows.h>

#include <atomic>

namespace {

constexpr int kCreateTextureIndex = 23;
constexpr int kLockRectIndex = 19;
constexpr int kUnlockRectIndex = 20;
constexpr int kMostObservers = 4;

using LockRect_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DTexture9*, UINT, D3DLOCKED_RECT*, const RECT*, DWORD);
using UnlockRect_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DTexture9*, UINT);
using CreateTexture_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL,
	IDirect3DTexture9**, HANDLE*);

GameHook<LockRect_t> g_lockHook("IDirect3DTexture9::LockRect");
GameHook<UnlockRect_t> g_unlockHook("IDirect3DTexture9::UnlockRect");

SRWLOCK g_observerLock = SRWLOCK_INIT;
SRWLOCK g_hookLock = SRWLOCK_INIT;
TextureLocks::IObserver* g_observers[kMostObservers] = {};
std::atomic<int> g_observerCount{ 0 };
IDirect3DDevice9* g_device = nullptr;
void** g_deviceVtable = nullptr;

void Tell(const TextureLocks::LockCall& call)
{
	if (g_observerCount.load(std::memory_order_acquire) == 0)
		return;

	AcquireSRWLockShared(&g_observerLock);
	const int count = g_observerCount.load(std::memory_order_relaxed);
	for (int index = 0; index < count; ++index)
		g_observers[index]->OnLockCall(call);
	ReleaseSRWLockShared(&g_observerLock);
}

HRESULT STDMETHODCALLTYPE HookedLockRect(IDirect3DTexture9* texture, UINT level, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags)
{
	const int64_t began = Profiler::Now();
	const HRESULT result = g_lockHook.Original()(texture, level, locked, rect, flags);
	if (SUCCEEDED(result))
		Tell({ texture, flags, false, Profiler::Now() - began });
	return result;
}

HRESULT STDMETHODCALLTYPE HookedUnlockRect(IDirect3DTexture9* texture, UINT level)
{
	const int64_t began = Profiler::Now();
	const HRESULT result = g_unlockHook.Original()(texture, level);
	if (SUCCEEDED(result))
		Tell({ texture, 0, true, Profiler::Now() - began });
	return result;
}

bool CreateHooksLocked()
{
	if (g_lockHook.IsLive())
		return true;

	if (g_device == nullptr || g_deviceVtable == nullptr)
		return false;

	const CreateTexture_t create = reinterpret_cast<CreateTexture_t>(g_deviceVtable[kCreateTextureIndex]);
	IDirect3DTexture9* probe = nullptr;
	if (FAILED(create(g_device, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &probe, nullptr)) || probe == nullptr)
	{
		LOG("[TextureLocks] no texture to find LockRect on");
		return false;
	}

	void** const vtable = *reinterpret_cast<void***>(probe);
	const bool created = g_lockHook.Create(vtable[kLockRectIndex], &HookedLockRect) &&
		g_unlockHook.Create(vtable[kUnlockRectIndex], &HookedUnlockRect);
	probe->Release();
	if (!created)
		LOG("[TextureLocks] the LockRect hooks could not be created");

	return created;
}

void SyncHooks()
{
	AcquireSRWLockExclusive(&g_hookLock);
	const bool enabled = g_observerCount.load(std::memory_order_acquire) > 0;
	if (enabled && !CreateHooksLocked())
	{
		ReleaseSRWLockExclusive(&g_hookLock);
		return;
	}

	g_lockHook.SetEnabled(enabled);
	g_unlockHook.SetEnabled(enabled);
	ReleaseSRWLockExclusive(&g_hookLock);
}

}

void TextureLocks::AttachDevice(IDirect3DDevice9* device, void** deviceVtable)
{
	AcquireSRWLockExclusive(&g_hookLock);
	g_device = device;
	g_deviceVtable = deviceVtable;
	ReleaseSRWLockExclusive(&g_hookLock);
	SyncHooks();
}

bool TextureLocks::AddObserver(IObserver* observer)
{
	if (observer == nullptr)
		return false;

	AcquireSRWLockExclusive(&g_observerLock);
	const int count = g_observerCount.load(std::memory_order_relaxed);
	for (int index = 0; index < count; ++index)
	{
		if (g_observers[index] == observer)
		{
			ReleaseSRWLockExclusive(&g_observerLock);
			return true;
		}
	}

	if (count >= kMostObservers)
	{
		ReleaseSRWLockExclusive(&g_observerLock);
		return false;
	}

	g_observers[count] = observer;
	g_observerCount.store(count + 1, std::memory_order_release);
	ReleaseSRWLockExclusive(&g_observerLock);
	SyncHooks();
	return true;
}

void TextureLocks::RemoveObserver(IObserver* observer)
{
	AcquireSRWLockExclusive(&g_observerLock);
	const int count = g_observerCount.load(std::memory_order_relaxed);
	for (int index = 0; index < count; ++index)
	{
		if (g_observers[index] != observer)
			continue;

		g_observers[index] = g_observers[count - 1];
		g_observers[count - 1] = nullptr;
		g_observerCount.store(count - 1, std::memory_order_release);
		break;
	}
	ReleaseSRWLockExclusive(&g_observerLock);

	SyncHooks();
}

void TextureLocks::NotifyWrite(IDirect3DTexture9* texture, DWORD flags)
{
	if (texture == nullptr || (flags & D3DLOCK_READONLY) != 0)
		return;

	Tell({ texture, flags, false, 0 });
}
