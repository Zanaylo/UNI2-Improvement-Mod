#include "Network/Steam/SteamCallbackGate.h"

#include "Core/logger.h"
#include "Hooks/ImportPatch.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace {

class CallbackBase
{
public:
	virtual void Run(void* param) = 0;
	virtual void Run(void* param, bool ioFailure, uint64_t call) = 0;
	virtual int GetCallbackSizeBytes() = 0;

	uint8_t flags = 0;
	int id = 0;
};

typedef void(__cdecl* RegisterCallbackFn)(CallbackBase*, int);
typedef void(__cdecl* UnregisterCallbackFn)(CallbackBase*);

constexpr int kGameLobbyJoinRequested = 333;
constexpr int kLobbyInvite = 503;
constexpr int kLobbyEnter = 504;
constexpr int kLobbyDataUpdate = 505;
constexpr int kLobbyChatUpdate = 506;
constexpr int kLobbyChatMsg = 507;
constexpr int kLobbyGameCreated = 509;
constexpr int kLobbyMatchList = 510;
constexpr int kLobbyKicked = 512;
constexpr int kLobbyCreated = 513;
constexpr int kMostFilters = 8;
constexpr int kMostProxies = 48;

struct Filter
{
	SteamCallbackGate::DropFn drop = nullptr;
	void* user = nullptr;
};

SRWLOCK g_filterLock = SRWLOCK_INIT;
SRWLOCK g_proxyLock = SRWLOCK_INIT;
RegisterCallbackFn g_register = nullptr;
UnregisterCallbackFn g_unregister = nullptr;
Filter g_filters[kMostFilters];
std::atomic<int> g_wrapped{ 0 };
bool g_patchedRegister = false;
bool g_patchedUnregister = false;

bool IsGated(int id)
{
	switch (id)
	{
	case kGameLobbyJoinRequested:
	case kLobbyInvite:
	case kLobbyEnter:
	case kLobbyDataUpdate:
	case kLobbyChatUpdate:
	case kLobbyChatMsg:
	case kLobbyGameCreated:
	case kLobbyMatchList:
	case kLobbyKicked:
	case kLobbyCreated:
		return true;
	default:
		return false;
	}
}

bool ShouldDrop(int id, const void* param)
{
	if (param == nullptr)
		return false;

	Filter snapshot[kMostFilters] = {};
	int count = 0;

	AcquireSRWLockShared(&g_filterLock);

	for (const Filter& filter : g_filters)
	{
		if (filter.drop != nullptr)
			snapshot[count++] = filter;
	}

	ReleaseSRWLockShared(&g_filterLock);

	for (int i = 0; i < count; ++i)
	{
		if (snapshot[i].drop(id, param, snapshot[i].user))
			return true;
	}

	return false;
}

class Proxy final : public CallbackBase
{
public:
	void Bind(CallbackBase* inner, int callback)
	{
		m_inner = inner;
		m_callback = callback;
	}

	CallbackBase* Inner() const { return m_inner; }

	void Run(void* param) override
	{
		if (!ShouldDrop(m_callback, param))
			m_inner->Run(param);
	}

	void Run(void* param, bool ioFailure, uint64_t call) override
	{
		if (!ShouldDrop(m_callback, param))
			m_inner->Run(param, ioFailure, call);
	}

	int GetCallbackSizeBytes() override
	{
		return m_inner->GetCallbackSizeBytes();
	}

private:
	CallbackBase* m_inner = nullptr;
	int m_callback = 0;
};

Proxy g_proxies[kMostProxies];
bool g_used[kMostProxies] = {};

Proxy* TakeProxy(CallbackBase* inner, int id)
{
	AcquireSRWLockExclusive(&g_proxyLock);

	for (int i = 0; i < kMostProxies; ++i)
	{
		if (g_used[i])
			continue;

		g_proxies[i].Bind(inner, id);
		g_used[i] = true;
		ReleaseSRWLockExclusive(&g_proxyLock);
		return &g_proxies[i];
	}

	ReleaseSRWLockExclusive(&g_proxyLock);
	return nullptr;
}

int ProxyIndexOf(CallbackBase* inner)
{
	AcquireSRWLockShared(&g_proxyLock);

	for (int i = 0; i < kMostProxies; ++i)
	{
		if (g_used[i] && g_proxies[i].Inner() == inner)
		{
			ReleaseSRWLockShared(&g_proxyLock);
			return i;
		}
	}

	ReleaseSRWLockShared(&g_proxyLock);
	return -1;
}

void __cdecl GatedRegister(CallbackBase* callback, int id)
{
	if (callback == nullptr || !IsGated(id))
	{
		g_register(callback, id);
		return;
	}

	Proxy* const proxy = TakeProxy(callback, id);

	if (proxy == nullptr)
	{
		g_register(callback, id);
		return;
	}

	g_register(proxy, id);

	callback->flags = proxy->flags;
	callback->id = proxy->id;
	g_wrapped.fetch_add(1, std::memory_order_relaxed);
}

void __cdecl GatedUnregister(CallbackBase* callback)
{
	const int index = ProxyIndexOf(callback);

	if (index < 0)
	{
		g_unregister(callback);
		return;
	}

	g_unregister(&g_proxies[index]);
	callback->flags = g_proxies[index].flags;

	AcquireSRWLockExclusive(&g_proxyLock);
	g_proxies[index].Bind(nullptr, 0);
	g_used[index] = false;
	ReleaseSRWLockExclusive(&g_proxyLock);
}

bool Patch(const char* name, void* replacement, void** original)
{
	void* previous = nullptr;

	if (!ImportPatch::Replace(GetModuleHandleA(nullptr), "steam_api.dll", name, replacement, &previous) ||
		previous == nullptr)
		return false;

	if (previous != replacement)
		*original = previous;

	return true;
}

bool PatchRegister()
{
	return Patch("SteamAPI_RegisterCallback", reinterpret_cast<void*>(&GatedRegister),
		reinterpret_cast<void**>(&g_register));
}

bool PatchUnregister()
{
	return Patch("SteamAPI_UnregisterCallback", reinterpret_cast<void*>(&GatedUnregister),
		reinterpret_cast<void**>(&g_unregister));
}

}

void SteamCallbackGate::InstallEarly()
{
	g_patchedRegister = PatchRegister();
	g_patchedUnregister = PatchUnregister();
}

void SteamCallbackGate::Verify()
{
	const bool registerNow = PatchRegister();
	const bool unregisterNow = PatchUnregister();

	LOG("SteamCallbackGate: early %d/%d, now %d/%d, %d game lobby callback(s) wrapped", g_patchedRegister ? 1 : 0,
		g_patchedUnregister ? 1 : 0, registerNow ? 1 : 0, unregisterNow ? 1 : 0, g_wrapped.load());
}

bool SteamCallbackGate::AddFilter(DropFn drop, void* user)
{
	if (drop == nullptr)
		return false;

	AcquireSRWLockExclusive(&g_filterLock);

	for (Filter& filter : g_filters)
	{
		if (filter.drop != nullptr)
			continue;

		filter.user = user;
		filter.drop = drop;
		ReleaseSRWLockExclusive(&g_filterLock);
		return true;
	}

	ReleaseSRWLockExclusive(&g_filterLock);
	return false;
}

void SteamCallbackGate::ClearFilters()
{
	AcquireSRWLockExclusive(&g_filterLock);

	for (Filter& filter : g_filters)
	{
		filter.drop = nullptr;
		filter.user = nullptr;
	}

	ReleaseSRWLockExclusive(&g_filterLock);
}
