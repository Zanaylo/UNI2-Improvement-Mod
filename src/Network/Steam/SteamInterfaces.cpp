#include "Network/Steam/SteamInterfaces.h"

#include "Core/logger.h"

#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kPlayerCountCallback = 1107;

struct PingLocation
{
	uint8_t data[SteamInterfaces::kPingLocationBytes];
};

using Accessor_t = void*(__cdecl*)();
using GetSteamId_t = uint64_t(__cdecl*)(void*);
using SetLobbyMemberData_t = void(__cdecl*)(void*, uint64_t, const char*, const char*);
using SetLobbyData_t = bool(__cdecl*)(void*, uint64_t, const char*, const char*);
using LobbyCount_t = int(__cdecl*)(void*, uint64_t);
using GetLobbyByIndex_t = uint64_t(__cdecl*)(void*, int);
using GetLobbyMemberByIndex_t = uint64_t(__cdecl*)(void*, uint64_t, int);
using GetLobbyMemberData_t = const char*(__cdecl*)(void*, uint64_t, uint64_t, const char*);
using GetLobbyData_t = const char*(__cdecl*)(void*, uint64_t, const char*);
using GetLobbyOwner_t = uint64_t(__cdecl*)(void*, uint64_t);
using GetLaunchCommandLine_t = int(__cdecl*)(void*, char*, int);
using GetLaunchQueryParam_t = const char*(__cdecl*)(void*, const char*);
using GetNumberOfCurrentPlayers_t = uint64_t(__cdecl*)(void*);
using IsAPICallCompleted_t = bool(__cdecl*)(void*, uint64_t, bool*);
using GetAPICallResult_t = bool(__cdecl*)(void*, uint64_t, void*, int, int, bool*);
using GetLocalPingLocation_t = float(__cdecl*)(void*, PingLocation*);
using ConvertPingLocation_t = void(__cdecl*)(void*, const PingLocation*, char*, int);
using GetAuthSessionTicket_t = uint32_t(__cdecl*)(void*, void*, int, uint32_t*);
using CancelAuthTicket_t = void(__cdecl*)(void*, uint32_t);

SRWLOCK g_initLock = SRWLOCK_INIT;
HMODULE g_steam = nullptr;
std::atomic<bool> g_ready{ false };

Accessor_t g_userAccessor = nullptr;
Accessor_t g_matchmakingAccessor = nullptr;
Accessor_t g_utilsAccessor = nullptr;
Accessor_t g_userStatsAccessor = nullptr;
Accessor_t g_steamUtilsAccessor = nullptr;
Accessor_t g_appsAccessor = nullptr;

GetSteamId_t g_getSteamId = nullptr;
SetLobbyMemberData_t g_setLobbyMemberData = nullptr;
SetLobbyData_t g_setLobbyData = nullptr;
LobbyCount_t g_getNumLobbyMembers = nullptr;
LobbyCount_t g_getLobbyMemberLimit = nullptr;
GetLobbyByIndex_t g_getLobbyByIndex = nullptr;
GetLobbyMemberByIndex_t g_getLobbyMemberByIndex = nullptr;
GetLobbyMemberData_t g_getLobbyMemberData = nullptr;
GetLobbyData_t g_getLobbyData = nullptr;
GetLobbyOwner_t g_getLobbyOwner = nullptr;
GetLaunchCommandLine_t g_getLaunchCommandLine = nullptr;
GetLaunchQueryParam_t g_getLaunchQueryParam = nullptr;
GetNumberOfCurrentPlayers_t g_getNumberOfCurrentPlayers = nullptr;
IsAPICallCompleted_t g_isApiCallCompleted = nullptr;
GetAPICallResult_t g_getApiCallResult = nullptr;
GetLocalPingLocation_t g_getLocalPingLocation = nullptr;
ConvertPingLocation_t g_convertPingLocation = nullptr;
GetAuthSessionTicket_t g_getAuthSessionTicket = nullptr;
CancelAuthTicket_t g_cancelAuthTicket = nullptr;

char g_status[192] = "not started";

template <typename T>
T Resolve(const char* name)
{
	return reinterpret_cast<T>(GetProcAddress(g_steam, name));
}

void* CallAccessor(Accessor_t accessor)
{
	if (accessor == nullptr)
		return nullptr;

	void* result = nullptr;

	__try
	{
		result = accessor();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		result = nullptr;
	}

	return result;
}

int CallLobbyCount(LobbyCount_t function, uint64_t lobby)
{
	if (!g_ready || function == nullptr || lobby == 0)
		return 0;

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);

	if (matchmaking == nullptr)
		return 0;

	int count = 0;

	__try
	{
		count = function(matchmaking, lobby);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		count = 0;
	}

	return count;
}

}

bool SteamInterfaces::Initialize()
{
	if (g_ready.load(std::memory_order_acquire))
		return true;

	AcquireSRWLockExclusive(&g_initLock);

	if (g_ready.load(std::memory_order_relaxed))
	{
		ReleaseSRWLockExclusive(&g_initLock);
		return true;
	}

	g_steam = GetModuleHandleA("steam_api.dll");
	if (g_steam == nullptr)
	{
		strncpy_s(g_status, "steam_api.dll is not loaded", _TRUNCATE);
		ReleaseSRWLockExclusive(&g_initLock);
		return false;
	}

	g_userAccessor = Resolve<Accessor_t>("SteamAPI_SteamUser_v021");
	g_matchmakingAccessor = Resolve<Accessor_t>("SteamAPI_SteamMatchmaking_v009");
	g_utilsAccessor = Resolve<Accessor_t>("SteamAPI_SteamNetworkingUtils_SteamAPI_v004");

	g_getSteamId = Resolve<GetSteamId_t>("SteamAPI_ISteamUser_GetSteamID");
	g_setLobbyMemberData =
		Resolve<SetLobbyMemberData_t>("SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
	g_setLobbyData =
		Resolve<SetLobbyData_t>("SteamAPI_ISteamMatchmaking_SetLobbyData");
	g_userStatsAccessor = Resolve<Accessor_t>("SteamAPI_SteamUserStats_v012");
	g_steamUtilsAccessor = Resolve<Accessor_t>("SteamAPI_SteamUtils_v010");

	g_getNumberOfCurrentPlayers = Resolve<GetNumberOfCurrentPlayers_t>(
		"SteamAPI_ISteamUserStats_GetNumberOfCurrentPlayers");
	g_isApiCallCompleted =
		Resolve<IsAPICallCompleted_t>("SteamAPI_ISteamUtils_IsAPICallCompleted");
	g_getApiCallResult = Resolve<GetAPICallResult_t>("SteamAPI_ISteamUtils_GetAPICallResult");

	g_getNumLobbyMembers = Resolve<LobbyCount_t>("SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");
	g_getLobbyMemberLimit = Resolve<LobbyCount_t>("SteamAPI_ISteamMatchmaking_GetLobbyMemberLimit");
	g_getLobbyByIndex = Resolve<GetLobbyByIndex_t>("SteamAPI_ISteamMatchmaking_GetLobbyByIndex");
	g_getLobbyMemberByIndex =
		Resolve<GetLobbyMemberByIndex_t>("SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
	g_getLobbyMemberData =
		Resolve<GetLobbyMemberData_t>("SteamAPI_ISteamMatchmaking_GetLobbyMemberData");
	g_getLobbyData = Resolve<GetLobbyData_t>("SteamAPI_ISteamMatchmaking_GetLobbyData");
	g_getLobbyOwner = Resolve<GetLobbyOwner_t>("SteamAPI_ISteamMatchmaking_GetLobbyOwner");
	g_appsAccessor = Resolve<Accessor_t>("SteamAPI_SteamApps_v008");
	g_getLaunchCommandLine = Resolve<GetLaunchCommandLine_t>("SteamAPI_ISteamApps_GetLaunchCommandLine");
	g_getLaunchQueryParam = Resolve<GetLaunchQueryParam_t>("SteamAPI_ISteamApps_GetLaunchQueryParam");
	g_getLocalPingLocation =
		Resolve<GetLocalPingLocation_t>("SteamAPI_ISteamNetworkingUtils_GetLocalPingLocation");
	g_convertPingLocation =
		Resolve<ConvertPingLocation_t>("SteamAPI_ISteamNetworkingUtils_ConvertPingLocationToString");
	g_getAuthSessionTicket = Resolve<GetAuthSessionTicket_t>("SteamAPI_ISteamUser_GetAuthSessionTicket");
	g_cancelAuthTicket = Resolve<CancelAuthTicket_t>("SteamAPI_ISteamUser_CancelAuthTicket");

	if (g_matchmakingAccessor == nullptr || g_setLobbyMemberData == nullptr)
	{
		strncpy_s(g_status, "steam_api.dll has no flat matchmaking exports", _TRUNCATE);
		LOG("SteamInterfaces: %s", g_status);
		ReleaseSRWLockExclusive(&g_initLock);
		return false;
	}

	sprintf_s(g_status, "flat API resolved%s",
		g_getLocalPingLocation != nullptr ? "" : ", no ping location export");
	g_ready.store(true, std::memory_order_release);
	ReleaseSRWLockExclusive(&g_initLock);
	LOG("SteamInterfaces: %s", g_status);
	return true;
}

bool SteamInterfaces::IsReady()
{
	return g_ready.load(std::memory_order_acquire);
}

uint64_t SteamInterfaces::GetLocalSteamId()
{
	if (!g_ready && !Initialize())
		return 0;

	void* user = CallAccessor(g_userAccessor);
	if (user == nullptr || g_getSteamId == nullptr)
		return 0;

	uint64_t id = 0;

	__try
	{
		id = g_getSteamId(user);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		id = 0;
	}

	return id;
}

bool SteamInterfaces::SetLobbyMemberData(uint64_t lobby, const char* key, const char* value)
{
	if (!g_ready && !Initialize())
		return false;

	if (lobby == 0 || key == nullptr || value == nullptr)
		return false;

	void* matchmaking = CallAccessor(g_matchmakingAccessor);
	if (matchmaking == nullptr)
		return false;

	__try
	{
		g_setLobbyMemberData(matchmaking, lobby, key, value);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

bool SteamInterfaces::SetLobbyData(uint64_t lobby, const char* key, const char* value)
{
	if (!g_ready && !Initialize())
		return false;

	if (g_setLobbyData == nullptr || lobby == 0 || key == nullptr || value == nullptr)
		return false;

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);
	if (matchmaking == nullptr)
		return false;

	bool ok = false;

	__try
	{
		ok = g_setLobbyData(matchmaking, lobby, key, value);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		ok = false;
	}

	return ok;
}

int SteamInterfaces::GetNumLobbyMembers(uint64_t lobby)
{
	return CallLobbyCount(g_getNumLobbyMembers, lobby);
}

int SteamInterfaces::GetLobbyMemberLimit(uint64_t lobby)
{
	return CallLobbyCount(g_getLobbyMemberLimit, lobby);
}

uint64_t SteamInterfaces::GetLobbyByIndex(int index)
{
	if (!g_ready || g_getLobbyByIndex == nullptr || index < 0)
		return 0;

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);
	if (matchmaking == nullptr)
		return 0;

	uint64_t lobby = 0;

	__try
	{
		lobby = g_getLobbyByIndex(matchmaking, index);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		lobby = 0;
	}

	return lobby;
}

uint64_t SteamInterfaces::GetLobbyMemberByIndex(uint64_t lobby, int index)
{
	if (!g_ready || g_getLobbyMemberByIndex == nullptr || lobby == 0 || index < 0)
		return 0;

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);

	if (matchmaking == nullptr)
		return 0;

	uint64_t member = 0;

	__try
	{
		member = g_getLobbyMemberByIndex(matchmaking, lobby, index);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		member = 0;
	}

	return member;
}

const char* SteamInterfaces::GetLobbyMemberData(uint64_t lobby, uint64_t member, const char* key)
{
	if (!g_ready || g_getLobbyMemberData == nullptr || lobby == 0 || member == 0 || key == nullptr)
		return "";

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);

	if (matchmaking == nullptr)
		return "";

	const char* value = nullptr;

	__try
	{
		value = g_getLobbyMemberData(matchmaking, lobby, member, key);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		value = nullptr;
	}

	return value != nullptr ? value : "";
}

const char* SteamInterfaces::GetLobbyData(uint64_t lobby, const char* key)
{
	if (!g_ready || g_getLobbyData == nullptr || lobby == 0 || key == nullptr)
		return "";

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);

	if (matchmaking == nullptr)
		return "";

	const char* value = nullptr;

	__try
	{
		value = g_getLobbyData(matchmaking, lobby, key);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		value = nullptr;
	}

	return value != nullptr ? value : "";
}

uint64_t SteamInterfaces::GetLobbyOwner(uint64_t lobby)
{
	if (!g_ready || g_getLobbyOwner == nullptr || lobby == 0)
		return 0;

	void* const matchmaking = CallAccessor(g_matchmakingAccessor);

	if (matchmaking == nullptr)
		return 0;

	uint64_t owner = 0;

	__try
	{
		owner = g_getLobbyOwner(matchmaking, lobby);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		owner = 0;
	}

	return owner;
}

bool SteamInterfaces::GetLaunchCommandLine(char* out, int size)
{
	if (out == nullptr || size <= 0)
		return false;

	out[0] = 0;

	if (!g_ready || g_getLaunchCommandLine == nullptr)
		return false;

	void* const apps = CallAccessor(g_appsAccessor);

	if (apps == nullptr)
		return false;

	int written = 0;

	__try
	{
		written = g_getLaunchCommandLine(apps, out, size);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		written = 0;
	}

	out[size - 1] = 0;
	return written > 0 && out[0] != 0;
}

const char* SteamInterfaces::GetLaunchQueryParam(const char* key)
{
	if (!g_ready || g_getLaunchQueryParam == nullptr || key == nullptr)
		return "";

	void* const apps = CallAccessor(g_appsAccessor);

	if (apps == nullptr)
		return "";

	const char* value = nullptr;

	__try
	{
		value = g_getLaunchQueryParam(apps, key);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		value = nullptr;
	}

	return value != nullptr ? value : "";
}

uint64_t SteamInterfaces::RequestPlayerCount()
{
	if (!g_ready || g_getNumberOfCurrentPlayers == nullptr)
		return 0;

	void* const stats = CallAccessor(g_userStatsAccessor);

	if (stats == nullptr)
		return 0;

	uint64_t call = 0;

	__try
	{
		call = g_getNumberOfCurrentPlayers(stats);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		call = 0;
	}

	return call;
}

bool SteamInterfaces::TakePlayerCount(uint64_t call, int& outPlayers, bool& outFailed)
{
	outFailed = false;

	if (!g_ready || call == 0 || g_isApiCallCompleted == nullptr || g_getApiCallResult == nullptr)
		return false;

	void* const utils = CallAccessor(g_steamUtilsAccessor);

	if (utils == nullptr)
		return false;

	struct Result
	{
		uint8_t success;
		uint8_t pad[3];
		int32_t players;
	};

	Result result = {};
	bool failed = false;
	bool done = false;

	__try
	{
		if (!g_isApiCallCompleted(utils, call, &failed))
			return false;

		done = g_getApiCallResult(utils, call, &result, static_cast<int>(sizeof(result)),
			kPlayerCountCallback, &failed);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		outFailed = true;
		return true;
	}

	if (!done || failed || result.success == 0)
	{
		outFailed = true;
		return true;
	}

	outPlayers = result.players;
	return true;
}

bool SteamInterfaces::GetLocalPingLocation(char* out, int size)
{
	if (out == nullptr || size <= 0)
		return false;

	out[0] = '\0';

	if (!g_ready && !Initialize())
		return false;

	if (g_getLocalPingLocation == nullptr || g_convertPingLocation == nullptr)
		return false;

	void* utils = CallAccessor(g_utilsAccessor);
	if (utils == nullptr)
		return false;

	PingLocation location = {};
	char text[kPingLocationStringMax] = {};

	__try
	{
		if (g_getLocalPingLocation(utils, &location) < 0.0f)
			return false;

		g_convertPingLocation(utils, &location, text, sizeof(text));
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	if (text[0] == '\0')
		return false;

	strncpy_s(out, size, text, _TRUNCATE);
	return true;
}

bool SteamInterfaces::GetAuthSessionTicket(std::vector<uint8_t>& out, uint32_t& outHandle)
{
	out.clear();
	outHandle = kNoAuthTicket;

	if (!g_ready && !Initialize())
		return false;

	void* const user = CallAccessor(g_userAccessor);

	if (user == nullptr || g_getAuthSessionTicket == nullptr)
		return false;

	uint8_t ticket[kAuthTicketMaxBytes] = {};
	uint32_t length = 0;
	uint32_t handle = kNoAuthTicket;

	__try
	{
		handle = g_getAuthSessionTicket(user, ticket, static_cast<int>(sizeof(ticket)), &length);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		handle = kNoAuthTicket;
	}

	if (handle == kNoAuthTicket || length == 0 || length > sizeof(ticket))
		return false;

	out.assign(ticket, ticket + length);
	outHandle = handle;
	return true;
}

void SteamInterfaces::CancelAuthTicket(uint32_t handle)
{
	if (handle == kNoAuthTicket || g_cancelAuthTicket == nullptr)
		return;

	void* const user = CallAccessor(g_userAccessor);

	if (user == nullptr)
		return;

	__try
	{
		g_cancelAuthTicket(user, handle);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}

const char* SteamInterfaces::GetStatusText()
{
	return g_status;
}
