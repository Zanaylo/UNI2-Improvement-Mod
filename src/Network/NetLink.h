#pragma once

#include <Windows.h>

#include <cstdint>

namespace NetLink
{
	enum Backend
	{
		Backend_None,
		Backend_Players,
		Backend_Spectator,
		Backend_Custom,
		Backend_Unknown
	};

	struct CustomSessionInfo
	{
		uint64_t peerId;
		uint32_t peerState;
		int players;
		int spectators;
		int ping;
		int kbps;
		int pending;
		int localBehind;
		int remoteBehind;
		bool synchronizing;
		bool isSpectator;
	};

	using CustomSessionFn = bool(__stdcall*)(uintptr_t session, CustomSessionInfo& out, void* user);
	using ConfirmedFrameFn = int(__stdcall*)(uintptr_t session, void* user);
	using ReadConfirmedInputFn = bool(__stdcall*)(uintptr_t session, int frame, uint8_t* out32, void* user);

	void SetCustomProvider(CustomSessionFn fn, void* user);
	void SetConfirmedInputProvider(ConfirmedFrameFn getConfirmed, ReadConfirmedInputFn readInput, void* user);
	int CustomConfirmedFrame(uintptr_t session);
	bool ReadCustomConfirmedInput(uintptr_t session, int frame, uint8_t* out32);

	struct Endpoint
	{
		uint64_t id;
		uint32_t state;
		int pending;
		int ping;
		int kbps;
		int localBehind;
		int remoteBehind;
	};

	struct Snapshot
	{
		DWORD tick;
		bool resolved;
		uint32_t session;
		uint32_t match;
		Backend backend;
		bool customSpectator;
		bool layoutValid;
		bool synchronizing;
		int players;
		int spectators;
		bool hasPeer;
		Endpoint peer;
		uint64_t lastPeer;
		DWORD peerSeenAt;
		uint64_t lobby;
		bool netplayActive;
		int netplayFrame;
		int rollbacks;
		int savedFrames;
		int pacePending;
		int paceLevel;
		bool presentSeen;
	};

	constexpr DWORD kSessionHoldMs = 5000;

	void OnPresent(int64_t modMicros);
	void Update();
	void NoteFocusChange(bool focused);

	const Snapshot& Current();
	void Copy(Snapshot& out);

	bool InSession(const Snapshot& snapshot);
	bool InSession();

	bool HasPeer();
	uint64_t Peer();
	bool PeerSeenWithin(DWORD milliseconds);

	bool IsBlind();
	uint64_t Lobby();

	const char* BackendName(Backend backend);
	const char* StateName(uint32_t state);
}
