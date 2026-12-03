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
	std::atomic<SteamCallbackGate::DropFn> drop{ nullptr };
	std::atomic<void*> user{ nullptr };
};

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

	for (Filter& filter : g_filters)
	{
		const SteamCallbackGate::DropFn drop = filter.drop.load(std::memory_order_acquire);

		if (drop != nullptr && drop(id, param, filter.user.load(std::memory_order_relaxed)))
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
std::atomic<bool> g_used[kMostProxies] = {};

Proxy* TakeProxy()
{
	for (int i = 0; i < kMostProxies; ++i)
	{
		bool expected = false;

		if (g_used[i].compare_exchange_strong(expected, true))
			return &g_proxies[i];
	}

	return nullptr;
}

int ProxyIndexOf(CallbackBase* inner)
{
	for (int i = 0; i < kMostProxies; ++i)
	{
		if (g_used[i].load() && g_proxies[i].Inner() == inner)
			return i;
	}

	return -1;
}

void __cdecl GatedRegister(CallbackBase* callback, int id)
{
	if (callback == nullptr || !IsGated(id))
	{
		g_register(callback, id);
		return;
	}

	Proxy* const proxy = TakeProxy();

	if (proxy == nullptr)
	{
		g_register(callback, id);
		return;
	}

	proxy->Bind(callback, id);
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
	g_used[index].store(false);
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

	for (Filter& filter : g_filters)
	{
		if (filter.drop.load(std::memory_order_acquire) != nullptr)
			continue;

		filter.user.store(user, std::memory_order_relaxed);
		filter.drop.store(drop, std::memory_order_release);
		return true;
	}

	return false;
}

void SteamCallbackGate::ClearFilters()
{
	for (Filter& filter : g_filters)
	{
		filter.drop.store(nullptr, std::memory_order_release);
		filter.user.store(nullptr, std::memory_order_relaxed);
	}
}
