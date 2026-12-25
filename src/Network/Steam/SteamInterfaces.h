#pragma once

#include <cstdint>
#include <vector>

namespace SteamInterfaces
{
	constexpr int kPingLocationBytes = 512;
	constexpr int kPingLocationStringMax = 1024;
	constexpr int kAuthTicketMaxBytes = 1024;
	constexpr uint32_t kNoAuthTicket = 0;

	bool Initialize();
	bool IsReady();

	uint64_t GetLocalSteamId();

	bool SetLobbyMemberData(uint64_t lobby, const char* key, const char* value);
	bool SetLobbyData(uint64_t lobby, const char* key, const char* value);

	int GetNumLobbyMembers(uint64_t lobby);
	int GetLobbyMemberLimit(uint64_t lobby);
	uint64_t GetLobbyByIndex(int index);
	uint64_t GetLobbyMemberByIndex(uint64_t lobby, int index);
	const char* GetLobbyMemberData(uint64_t lobby, uint64_t member, const char* key);
	const char* GetLobbyData(uint64_t lobby, const char* key);
	uint64_t GetLobbyOwner(uint64_t lobby);
	bool GetLaunchCommandLine(char* out, int size);
	const char* GetLaunchQueryParam(const char* key);

	uint64_t RequestPlayerCount();
	bool TakePlayerCount(uint64_t call, int& outPlayers, bool& outFailed);

	bool GetLocalPingLocation(char* out, int size);

	bool GetAuthSessionTicket(std::vector<uint8_t>& out, uint32_t& outHandle);
	void CancelAuthTicket(uint32_t handle);

	const char* GetStatusText();
}
