#include "Network/RoomWatch/RoomWatchViewer.h"

#include "Addons/AddonManager.h"
#include "Core/Config/Settings.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/MatchBlock.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Network/ModChannel.h"
#include "Network/ModPresence.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/OnlineTrainingBattle.h"
#include "Network/OnlineTrainingRoom.h"
#include "Network/RoomWatch/NextMatchRule.h"
#include "Network/RoomWatch/PostMatchBarrierRule.h"
#include "Network/RoomWatch/RoomWatchWire.h"
#include "Network/RoomWatch/SpectatorSides.h"
#include "Network/RoomWatch/WatchOffers.h"
#include "Network/SpectatorStore.h"
#include "Network/Steam/SteamInterfaces.h"

#include <Windows.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <vector>

namespace {

typedef void(__cdecl* RoomStepFn)();

enum class State
{
	Idle,
	Asking,
	Entering,
	Watching,
};

constexpr int kAsks = 5;
constexpr DWORD kAskEveryMs = 1000;
constexpr DWORD kReadyEveryMs = 500;
constexpr DWORD kAckEveryMs = 500;
constexpr DWORD kBarrierGraceMs = 2000;
constexpr DWORD kPostMatchBarrierGraceMs = 2500;
constexpr DWORD kEnterTimeoutMs = 45000;
constexpr DWORD kNextMatchWindowMs = 12000;
constexpr DWORD kMessageTtlMs = 5000;
constexpr DWORD kAckTtlMs = 1000;

State g_state = State::Idle;
uint64_t g_host = 0;
std::vector<uint64_t> g_candidates;
int g_asks = 0;
DWORD g_askedAt = 0;
DWORD g_enteredAt = 0;
DWORD g_readyAt = 0;
DWORD g_ackedAt = 0;
DWORD g_barrierSeenAt = 0;
PostMatchBarrierRule g_postMatchBarrier(kPostMatchBarrierGraceMs);
bool g_sessionSeen = false;
bool g_endpointAdded = false;
bool g_useGekkoStream = false;
bool g_setupFinished = false;
bool g_playerNamesApplied = false;
bool g_hostLeftDuringEnter = false;
int g_savedRemoteSide = 0;
uint64_t g_playerSteamIds[2] = {};
NextMatchRule g_nextMatch(kNextMatchWindowMs);
bool g_skipVersusScreen = false;
RoomWatchWire::Accepted g_accepted = {};
WatchOffers g_offers;
char g_status[192] = "not watching";

int ReadGameInt(uintptr_t rva)
{
	int value = 0;
	TryReadMemory(&value, reinterpret_cast<const void*>(RvaToAddress(rva)), sizeof(value));

	return value;
}

bool WriteGameInt(uintptr_t rva, int value)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), &value, sizeof(value));
}

bool WriteGameByte(uintptr_t rva, uint8_t value)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), &value, sizeof(value));
}

void Become(State state, const char* status)
{
	g_state = state;
	strncpy_s(g_status, status, _TRUNCATE);
	LOG("RoomWatchViewer: %s", g_status);
	NetLog::Write("room watch viewer: %s", g_status);
}

void SendTo(uint64_t to, RoomWatchWire::Type type, uint8_t detail = 0)
{
	const RoomWatchWire::Message message = RoomWatchWire::Make(type, detail);
	ModChannel::SendDirectTo(to, &message, sizeof(message), kMessageTtlMs, "room watch");
}

bool IsLocalGekkoEnabled()
{
	const AddonManager::Record* const addon = AddonManager::Find("gekkonet");
	return addon != nullptr && addon->loaded && addon->enabled &&
		Settings::GetInt("Addon.gekkonet", "Enabled", 1) != 0;
}

void Stop(const char* status)
{
	if (g_host != 0)
		SendTo(g_host, RoomWatchWire::Type_Leave);

	g_host = 0;
	g_candidates.clear();
	g_playerSteamIds[0] = 0;
	g_playerSteamIds[1] = 0;
	g_playerNamesApplied = false;
	g_hostLeftDuringEnter = false;
	g_useGekkoStream = false;
	SpectatorStore::SetFeedOnly(false);
	SpectatorStore::Hold(false);
	SpectatorStore::SetActive(false);
	Become(State::Idle, status);
}

bool IsIndividualSteamId(uint64_t id)
{
	return ((id >> 56) & 0xff) == 1 && ((id >> 52) & 0x0f) == 1;
}

uint64_t ReadRoomMemberSteamId(uint16_t member)
{
	if (member >= GameOffsets::kRoomMembers)
		return 0;

	uint64_t id = 0;
	const uintptr_t rva = GameOffsets::kRoomMemberSteamIds +
		static_cast<uintptr_t>(member) * GameOffsets::kRoomMemberNetStride;

	if (!TryReadMemory(&id, reinterpret_cast<const void*>(RvaToAddress(rva)), sizeof(id)) || !IsIndividualSteamId(id))
		return 0;

	return id;
}

void CaptureSeatedPlayers()
{
	uint16_t order[2] = {};
	TryReadMemory(order, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomOrder)), sizeof(order));

	g_playerSteamIds[0] = ReadRoomMemberSteamId(order[0]);
	g_playerSteamIds[1] = ReadRoomMemberSteamId(order[1]);

	NetLog::Write("room watch viewer: seated players order %u/%u -> %llu vs %llu",
		static_cast<unsigned>(order[0]), static_cast<unsigned>(order[1]),
		static_cast<unsigned long long>(g_playerSteamIds[0]),
		static_cast<unsigned long long>(g_playerSteamIds[1]));
}

bool NeedsPlayerNames()
{
	if (!IsIndividualSteamId(g_playerSteamIds[0]))
		return false;

	uint64_t current = 0;
	const uintptr_t addr = RvaToAddress(GameOffsets::kPlayerInfoObjects) + GameOffsets::kPlayerInfoSteamId;
	return !TryReadMemory(&current, reinterpret_cast<const void*>(addr), sizeof(current)) ||
		current != g_playerSteamIds[0];
}

void ApplyPlayerNames()
{
	for (int side = 0; side < 2; ++side)
	{
		if (!IsIndividualSteamId(g_playerSteamIds[side]))
			continue;

		const uintptr_t base = RvaToAddress(GameOffsets::kPlayerInfoObjects) +
			static_cast<uintptr_t>(side) * GameOffsets::kPlayerInfoStride;
		const int32_t present = 0;
		const uint8_t hasId = 1;
		const uint64_t steamId = g_playerSteamIds[side];

		TryWriteMemory(reinterpret_cast<void*>(base + GameOffsets::kPlayerInfoAbsent), &present, sizeof(present));
		TryWriteMemory(reinterpret_cast<void*>(base + GameOffsets::kPlayerInfoHasId), &hasId, sizeof(hasId));
		TryWriteMemory(reinterpret_cast<void*>(base + GameOffsets::kPlayerInfoSteamId), &steamId, sizeof(steamId));
	}
}

bool IsCandidate(uint64_t id)
{
	return std::find(g_candidates.begin(), g_candidates.end(), id) != g_candidates.end();
}

bool IsInCurrentLobby(uint64_t id)
{
	return id != 0 && ModPresence::InRoom() && ModPresence::HasMember(id);
}

uint64_t ReadSeatedHostSteamId()
{
	uint16_t first = 0;

	if (!TryReadMemory(&first, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomOrder)), sizeof(first)))
		return 0;

	return ReadRoomMemberSteamId(first);
}

bool IsValidAccepted(const RoomWatchWire::Accepted& accepted)
{
	const bool validSides = (accepted.localSide == 0 || accepted.localSide == 1) &&
		(accepted.remoteSide == 0 || accepted.remoteSide == 1) &&
		accepted.localSide != accepted.remoteSide;

	return validSides && accepted.confirmed >= -1;
}

std::vector<uint64_t> RoomMembersWithMod()
{
	const uint64_t self = SteamInterfaces::GetLocalSteamId();
	std::vector<uint64_t> found;
	ModPresence::Member member = {};

	for (int i = 0; ModPresence::MemberAt(i, member); ++i)
	{
		if (member.hasMod && member.id != 0 && member.id != self)
			found.push_back(member.id);
	}

	return found;
}

bool IsSeated()
{
	uint16_t order[2] = {};
	uint16_t local = 0;

	TryReadMemory(order, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomOrder)), sizeof(order));
	TryReadMemory(&local, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomLocalMember)), sizeof(local));

	return local == order[0] || local == order[1];
}

bool IsRoomOwner()
{
	uint16_t local = 0;
	uint16_t owner = GameOffsets::kRoomNoOwner;

	if (!TryReadMemory(&local, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomLocalMember)), sizeof(local)) ||
		!TryReadMemory(&owner, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRoomOwner)), sizeof(owner)))
	{
		return true;
	}

	return owner == GameOffsets::kRoomNoOwner || local == owner;
}

void LogRoomState(const char* when)
{
	NetLog::Write("room watch viewer: %s: room task 0x%x, scene %d, network exit stage %d, kind %d, online %d, sides "
		"%d/%d, battle start step %d, seed %d, stage %d, characters %d and %d", when, ReadGameInt(GameOffsets::kRoomTaskState),
		ReadGameInt(GameOffsets::kSceneId), ReadGameInt(GameOffsets::kNetworkExitStage), ReadGameInt(GameOffsets::kMatchKind),
		ReadGameInt(GameOffsets::kOnlineMatchFlag) & 0xff, ReadGameInt(GameOffsets::kMatchLocalSide),
		ReadGameInt(GameOffsets::kMatchRemoteSide), ReadGameInt(GameOffsets::kBattleStartSessionStep),
		ReadGameInt(GameOffsets::kMatchSeedCounter), ReadGameInt(GameOffsets::kBgPendingNumber),
		ReadGameInt(GameOffsets::kBattleCharaRecord),
		ReadGameInt(GameOffsets::kBattleCharaRecord + GameOffsets::kBattleCharaRecordStride));
}

void LogBlock(const char* whose, const int32_t* values)
{
	NetLog::Write("room watch viewer: %s match block: characters %d/%d/%d and %d/%d/%d, stage %d, bgm %d, rules %d %d %d %d",
		whose, values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8], values[9],
		values[10], values[11]);
}

bool TakeHostSides(const RoomWatchWire::Accepted& accepted)
{
	g_savedRemoteSide = ReadGameInt(GameOffsets::kMatchRemoteSide);

	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kMatchRecords)), accepted.records,
		sizeof(accepted.records)) &&
		WriteGameInt(GameOffsets::kMatchLocalSide, accepted.localSide) &&
		WriteGameInt(GameOffsets::kMatchRemoteSide, accepted.remoteSide);
}

bool ReturnToSpectatorSides()
{
	const bool settingsWin = (ReadGameInt(GameOffsets::kMatchSettingsWin) & 0xff) != 0;
	const int local = GameOffsets::kMatchSpectatorSide;

	return WriteGameInt(GameOffsets::kMatchLocalSide, local) &&
		WriteGameInt(GameOffsets::kMatchRemoteSide, g_savedRemoteSide) &&
		WriteGameInt(GameOffsets::kMatchSideFlag, SpectatorSides::IsNotFirstSide(local) ? 1 : 0) &&
		WriteGameInt(GameOffsets::kMatchViewSide, SpectatorSides::ViewSide(settingsWin, local, g_savedRemoteSide));
}

bool ApplyHostBlock(const RoomWatchWire::Accepted& accepted)
{
	MatchBlock::Block block = {};
	memcpy(block.values, accepted.block, sizeof(block.values));

	LogBlock("this machine's", MatchBlock::Capture().values);
	LogBlock("the host's", block.values);

	return MatchBlock::Apply(block);
}

bool RunRoomStep(uintptr_t rva)
{
	__try
	{
		reinterpret_cast<RoomStepFn>(CodeSignatures::Address(rva))();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

bool JoinAsRoomSpectator()
{
	return RunRoomStep(GameOffsets::kFnRoomSpectatorPrepare) &&
		RunRoomStep(GameOffsets::kFnRoomRulesToBattle) &&
		RunRoomStep(GameOffsets::kFnRoomMatchStarting);
}

bool LeaveRoomScreenForBattle()
{
	return WriteGameInt(GameOffsets::kMatchKind, GameOffsets::kMatchKindPlayer) &&
		WriteGameByte(GameOffsets::kOnlineMatchFlag, 1) &&
		WriteGameInt(GameOffsets::kNetworkCommand, GameOffsets::kNetworkCommandRoomBattle) &&
		WriteGameInt(GameOffsets::kNetworkExitResult, GameOffsets::kNetworkExitResultRoom) &&
		WriteGameInt(GameOffsets::kNetworkExitStage, GameOffsets::kNetworkExitStageDispatch);
}

bool IsRoomIdle(int task)
{
	return task == GameOffsets::kRoomTaskIdle || task == GameOffsets::kRoomTaskWaitingForMatch;
}

const char* EntryBlocker()
{
	if (ReadGameInt(GameOffsets::kSceneId) != static_cast<int>(GameOffsets::kSceneNetwork))
		return "you need to be on the room screen";

	if (!IsRoomIdle(ReadGameInt(GameOffsets::kRoomTaskState)))
		return "the room is not in a match this build knows how to join";

	if (ReadGameInt(GameOffsets::kRoomQuestion) != GameOffsets::kRoomQuestionNone)
		return "the room is asking you something, answer it first";

	if (IsSeated())
		return "you are one of the players";

	return nullptr;
}

void Enter(const RoomWatchWire::Accepted& accepted)
{
	LogRoomState("before entering");

	const char* const blocker = EntryBlocker();

	if (blocker != nullptr)
	{
		Stop(blocker);
		return;
	}

	WriteGameInt(GameOffsets::kMatchSeedCounter, accepted.seed);
	g_accepted = accepted;
	g_setupFinished = false;
	g_playerNamesApplied = false;
	g_hostLeftDuringEnter = false;
	CaptureSeatedPlayers();

	if (!TakeHostSides(accepted) || !JoinAsRoomSpectator() || !LeaveRoomScreenForBattle())
	{
		Stop("the game refused the room's spectator steps");
		return;
	}

	g_enteredAt = GetTickCount();
	g_barrierSeenAt = 0;
	g_sessionSeen = false;
	g_postMatchBarrier.Arm();
	g_nextMatch.OnWatchStarted();

	LogRoomState("after the room's spectator steps");
	Become(State::Entering, "joining the match in progress");
}

void AskToBeAdded(DWORD now)
{
	if (g_useGekkoStream || g_host == 0 || g_endpointAdded || g_hostLeftDuringEnter ||
		(g_readyAt != 0 && now - g_readyAt < kReadyEveryMs))
	{
		return;
	}

	g_readyAt = now;
	SendTo(g_host, RoomWatchWire::Type_Ready);
}

void OnAccepted(uint64_t from, const uint8_t* data, int size)
{
	if (g_state != State::Asking || !IsCandidate(from) || size < static_cast<int>(sizeof(RoomWatchWire::Accepted)))
		return;

	const uint64_t seatedHost = ReadSeatedHostSteamId();

	if (seatedHost != 0 && from != seatedHost)
		return;

	RoomWatchWire::Accepted accepted = {};
	memcpy(&accepted, data, sizeof(accepted));

	if (!IsValidAccepted(accepted))
	{
		NetLog::Write("room watch viewer: rejected malformed Accepted from %llu (sides %d/%d, confirmed %d)",
			static_cast<unsigned long long>(from), accepted.localSide, accepted.remoteSide, accepted.confirmed);
		return;
	}

	g_host = from;

	for (uint64_t other : g_candidates)
	{
		if (other != from)
			SendTo(other, RoomWatchWire::Type_Leave);
	}

	g_useGekkoStream = (accepted.message.detail & RoomWatchWire::kDetailCustomBackend) != 0 && IsLocalGekkoEnabled();
	NetLog::Write("room watch viewer: %llu hosts the match (%s), confirmed frame %d",
		static_cast<unsigned long long>(from), g_useGekkoStream ? "GekkoNet stream" : "ModChannel stream",
		accepted.confirmed);

	if (g_useGekkoStream)
	{
		SpectatorStore::Hold(false);
		SpectatorStore::SetActive(false);
	}

	g_readyAt = 0;
	g_endpointAdded = false;
	AskToBeAdded(GetTickCount());
	Enter(accepted);
}

void OnAdded(uint64_t from, const uint8_t* data, int size)
{
	if (from != g_host || size < static_cast<int>(sizeof(RoomWatchWire::Added)))
		return;

	RoomWatchWire::Added added = {};
	memcpy(&added, data, sizeof(added));

	g_endpointAdded = added.result == 0;

	if (g_endpointAdded && added.cursor == -2)
		SpectatorStore::SetFeedOnly(true);

	NetLog::Write("room watch viewer: the host %s this machine as a %s spectator (result %d, cursor %d)",
		g_endpointAdded ? "added" : "could NOT add",
		(g_endpointAdded && added.cursor == -2) ? "confirmed-input" : "GGPO",
		added.result, added.cursor);
}

void OnHistory(uint64_t from, const uint8_t* data, int size)
{
	if (from != g_host || size < static_cast<int>(sizeof(RoomWatchWire::History)))
		return;

	RoomWatchWire::History header = {};
	memcpy(&header, data, sizeof(header));

	if (header.count == 0 || header.count > RoomWatchWire::kMostFramesPerBatch ||
		header.bytes == 0 || header.bytes > RoomWatchWire::kInputBytes ||
		header.first < 0 || header.first > INT_MAX - static_cast<int>(header.count))
	{
		return;
	}

	const size_t expected = sizeof(header) + static_cast<size_t>(header.count) * static_cast<size_t>(header.bytes);

	if (static_cast<size_t>(size) < expected)
		return;

	SpectatorStore::StoreHistory(header.first, header.count, header.bytes, data + sizeof(header));
}

void OnHostLeft(uint64_t from)
{
	if (from != g_host || g_state == State::Idle)
		return;

	if (g_state == State::Watching)
	{
		g_nextMatch.OnMatchOver();
		SpectatorStore::MarkHostEnded();
		NetLog::Write("room watch viewer: the host's match ended, playing the rest from %d stored frame(s)",
			SpectatorStore::Contiguous() + 1);
		return;
	}

	if (g_state == State::Entering)
	{
		const bool stillOnRoomScreen =
			ReadGameInt(GameOffsets::kSceneId) == static_cast<int>(GameOffsets::kSceneNetwork) &&
			ReadGameInt(GameOffsets::kNetworkExitStage) != GameOffsets::kNetworkExitStageDispatch;

		if (!stillOnRoomScreen)
		{
			// Already past room dispatch into scene 15; keep FinishSetup and PassBarrier active
			// so the game does not hang at Barrier 5 and can close the session cleanly back to the room.
			g_hostLeftDuringEnter = true;
			g_nextMatch.OnMatchOver();
			SpectatorStore::MarkHostEnded();
			NetLog::Write("room watch viewer: the host's match ended while entering, letting the session close cleanly");
			return;
		}
	}

	Stop("the host stopped sharing the match");
}

void Ask(DWORD now)
{
	if (g_askedAt != 0 && now - g_askedAt < kAskEveryMs)
		return;

	if (g_asks >= kAsks)
	{
		Stop("the first player needs the mod with 'Let room members join my match' on");
		return;
	}

	++g_asks;
	g_askedAt = now;

	const uint8_t detail = IsLocalGekkoEnabled() ? RoomWatchWire::kDetailCustomBackend : 0;
	for (uint64_t candidate : g_candidates)
		SendTo(candidate, RoomWatchWire::Type_Join, detail);
}

void SendAck(DWORD now)
{
	if (g_useGekkoStream || g_hostLeftDuringEnter || now - g_ackedAt < kAckEveryMs)
		return;

	g_ackedAt = now;

	RoomWatchWire::Ack ack = {};
	ack.message = RoomWatchWire::Make(RoomWatchWire::Type_Ack, 0);
	ack.contiguous = SpectatorStore::Contiguous();
	ack.firstLive = SpectatorStore::FirstLive();
	ModChannel::SendDirectTo(g_host, &ack, sizeof(ack), kAckTtlMs, "room watch ack");
}

void ForceBattleReady()
{
	const int pad = ReadGameInt(GameOffsets::kNetplayPadSlot);

	WriteGameByte(GameOffsets::kExternalInputFlag, 1);
	WriteGameInt(GameOffsets::kExternalInputExtra, 0);
	WriteGameInt(GameOffsets::kNetplayPadSlotA, pad);
	WriteGameInt(GameOffsets::kNetplayPadOwnerA, 0);
	WriteGameInt(GameOffsets::kNetplayPadOwnerB, 1);
	WriteGameInt(GameOffsets::kNetplayPadSlotB, pad != 0 ? 1 : 0);
	WriteGameInt(GameOffsets::kRoomTaskState, GameOffsets::kRoomTaskBattle);
}

void PassBarrier(DWORD now)
{
	if (ReadGameInt(GameOffsets::kRoomTaskState) != GameOffsets::kRoomTaskBarrier)
	{
		g_barrierSeenAt = 0;
		return;
	}

	if (g_barrierSeenAt == 0)
	{
		g_barrierSeenAt = now;
		LogRoomState("the room reached its last barrier");
		return;
	}

	if (!g_hostLeftDuringEnter && now - g_barrierSeenAt < kBarrierGraceMs)
		return;

	ForceBattleReady();
	LogRoomState("the room's last barrier did not open for a late spectator, passed it the way the game does");
	g_barrierSeenAt = 0;
}



// The room's battle command clears this on dispatch, so it is set in the one frame before scene 15 starts and reads it.
void SkipVersusScreen()
{
	if (!g_skipVersusScreen || ReadGameInt(GameOffsets::kSceneRequest) == 0)
		return;

	WriteGameInt(GameOffsets::kBattleStartSkipVs, 1);
	LogRoomState("joining the next match, the VS screen is skipped");
}

void FinishSetup()
{
	if (g_setupFinished || ReadGameInt(GameOffsets::kSceneId) != GameOffsets::kSceneRoomBattleStart)
		return;

	g_setupFinished = true;
	SkipVersusScreen();
	LogRoomState("the game set the match up with the host's sides");

	const bool sides = ReturnToSpectatorSides();
	const bool block = ApplyHostBlock(g_accepted);
	ApplyPlayerNames();

	if (OnlineTrainingRoom::IsTrainingRoom())
		OnlineTrainingBattle::ActivateForSpectator();

	LogRoomState(sides && block ? "back to spectator sides, the host's match block applied" :
		"the spectator sides or the host's match block could not be written");
}

void Arrive(DWORD now)
{
	if (g_host != 0 && !g_hostLeftDuringEnter && NetLink::Lobby() != 0 && !IsInCurrentLobby(g_host))
	{
		NetLog::Write("room watch viewer: host %llu left the Steam lobby while entering",
			static_cast<unsigned long long>(g_host));
		OnHostLeft(g_host);
		if (g_state == State::Idle)
			return;
	}

	const NetLink::Snapshot& link = NetLink::Current();

	FinishSetup();
	PassBarrier(now);
	AskToBeAdded(now);
	SendAck(now);

	const bool isSpectatorSession = link.backend == NetLink::Backend_Spectator ||
		(link.backend == NetLink::Backend_Custom && link.customSpectator);

	if (isSpectatorSession)
		g_sessionSeen = true;

	if (g_hostLeftDuringEnter && !isSpectatorSession &&
		ReadGameInt(GameOffsets::kSceneId) == static_cast<int>(GameOffsets::kSceneNetwork) &&
		(g_sessionSeen || g_setupFinished))
	{
		LogRoomState("returned to the room after the host's match ended while entering");
		Stop("the match ended");
		return;
	}

	if (isSpectatorSession && !link.synchronizing && (g_useGekkoStream || g_endpointAdded || g_hostLeftDuringEnter))
	{
		ApplyPlayerNames();
		g_playerNamesApplied = true;
		Become(State::Watching, g_hostLeftDuringEnter ? "closing ended match" : "watching the match in progress");
		return;
	}

	if (now - g_enteredAt >= kEnterTimeoutMs)
	{
		LogRoomState("gave up entering");
		Stop("the match did not start here in time");
	}
}

void NoteHowTheWatchEnds()
{
	if (ReadGameInt(GameOffsets::kSceneId) == static_cast<int>(GameOffsets::kSceneWinDemo))
		g_nextMatch.OnMatchOver();

	if (ReadGameInt(GameOffsets::kRoomLeaveReason) == GameOffsets::kRoomLeaveReasonReturn)
		g_nextMatch.OnUserLeft();
}

void Follow(DWORD now)
{
	if (g_host != 0 && NetLink::Lobby() != 0 && !IsInCurrentLobby(g_host))
	{
		g_nextMatch.OnMatchOver();
		SpectatorStore::MarkHostEnded();
	}

	const NetLink::Snapshot& link = NetLink::Current();

	SendAck(now);

	const bool isSpectatorSession = link.backend == NetLink::Backend_Spectator ||
		(link.backend == NetLink::Backend_Custom && link.customSpectator);

	if (isSpectatorSession)
	{
		NoteHowTheWatchEnds();

		if (!g_playerNamesApplied || NeedsPlayerNames())
		{
			ApplyPlayerNames();
			g_playerNamesApplied = true;
		}
		g_sessionSeen = true;
		return;
	}

	if (!g_sessionSeen)
		return;

	LogRoomState("the spectator session ended");
	g_nextMatch.OnWatchEnded(now);
	Stop("the match ended");
}

void WriteRoomTask(int task, const char* when)
{
	WriteGameInt(GameOffsets::kRoomTaskState, task);
	LogRoomState(when);
}

void TakePostMatchStep(PostMatchBarrierRule::Step step)
{
	switch (step)
	{
	case PostMatchBarrierRule::Step::PassBarrier1:
		if (RunRoomStep(GameOffsets::kFnRoomPostBattleReset))
		{
			WriteRoomTask(GameOffsets::kRoomTaskPostMatchBarrier2,
				"post-match barrier 1 did not open for a spectator, passed it the way the game does");
		}
		return;
	case PostMatchBarrierRule::Step::PassBarrier2:
		WriteRoomTask(GameOffsets::kRoomTaskPostMatchCleanup,
			"post-match barrier 2 did not open for a spectator, passed it the way the game does");
		return;
	case PostMatchBarrierRule::Step::LeaveCleanup:
		WriteRoomTask(GameOffsets::kRoomTaskPostMatchBarrier3,
			"the players are already in another match, left the post-match cleanup");
		return;
	case PostMatchBarrierRule::Step::ReloadRoomScreen:
		WriteRoomTask(GameOffsets::kRoomTaskReloadScreen,
			"post-match barrier 3 did not open for a spectator, reloading the full room screen");
		return;
	case PostMatchBarrierRule::Step::EnterIdle:
		if (RunRoomStep(GameOffsets::kFnRoomEnterIdle))
			LogRoomState("post-match barrier 3 did not open for a spectator, entered room idle the way the game does");
		return;
	default:
		return;
	}
}

// A late spectator returning after the room already moved to a rematch misses room-wide barriers 1-3
// (0x0f/0x10/0x12 at 0x2d252b..0x2d25a2), leaving scene 49 stuck black until 0x2cc400 enters idle.
// Participating spectators and the room owner must never skip these barriers: FUN_006c69d0 requires
// exact barrier equality, so skipping deadlocks the room until the 60s timeout drops it.
void PassPostMatchBarrier(DWORD now)
{
	if (NetLink::Lobby() == 0 || !ModPresence::InRoom() ||
		NetLink::Current().backend != NetLink::Backend_None ||
		IsSeated() || IsRoomOwner())
	{
		g_postMatchBarrier.Disarm();
		return;
	}

	if (ReadGameInt(GameOffsets::kSceneId) != static_cast<int>(GameOffsets::kSceneNetwork))
	{
		g_postMatchBarrier.Reset();
		return;
	}

	const int task = ReadGameInt(GameOffsets::kRoomTaskState);
	const bool lightScreen = ReadGameInt(GameOffsets::kNetworkRoomScreenLight) == 1;

	TakePostMatchStep(g_postMatchBarrier.Update(task, lightScreen, now));
}

void MaybeJoinNextMatch(DWORD now)
{
	if (!g_nextMatch.MayJoin(now))
		return;

	if (NetLink::Lobby() == 0 || !ModPresence::InRoom() ||
		NetLink::Current().backend != NetLink::Backend_None || IsSeated())
	{
		g_nextMatch.Cancel();
		return;
	}

	if (EntryBlocker() != nullptr || !RoomWatchViewer::MatchOnOffer())
		return;

	g_nextMatch.Cancel();
	NetLog::Write("room watch viewer: another match is already running in this room, joining it");
	g_skipVersusScreen = RoomWatchViewer::WatchInProgress();
}

}

void RoomWatchViewer::Update()
{
	const DWORD now = GetTickCount();

	switch (g_state)
	{
	case State::Idle:
		PassPostMatchBarrier(now);
		MaybeJoinNextMatch(now);
		return;
	case State::Asking:
		Ask(now);
		return;
	case State::Entering:
		Arrive(now);
		return;
	case State::Watching:
		Follow(now);
		return;
	default:
		return;
	}
}

void RoomWatchViewer::Receive(uint8_t type, const uint8_t* data, int size, uint64_t from)
{
	switch (type)
	{
	case RoomWatchWire::Type_Accepted:
		OnAccepted(from, data, size);
		return;
	case RoomWatchWire::Type_Added:
		OnAdded(from, data, size);
		return;
	case RoomWatchWire::Type_History:
		OnHistory(from, data, size);
		return;
	case RoomWatchWire::Type_Leave:
		g_offers.Forget(from);
		OnHostLeft(from);
		return;
	case RoomWatchWire::Type_Available:
		if (IsInCurrentLobby(from))
			g_offers.Note(from, GetTickCount());
		return;
	default:
		return;
	}
}

bool RoomWatchViewer::MatchOnOffer()
{
	return g_offers.AnyFresh(GetTickCount());
}

bool RoomWatchViewer::WatchInProgress()
{
	if (g_state != State::Idle)
		return false;

	if (NetLink::Lobby() == 0 || !ModPresence::InRoom())
	{
		strncpy_s(g_status, "you are not in a room", _TRUNCATE);
		return false;
	}

	if (NetLink::Current().backend != NetLink::Backend_None)
	{
		strncpy_s(g_status, "you are already in a match", _TRUNCATE);
		return false;
	}

	std::vector<uint64_t> candidates = RoomMembersWithMod();

	if (candidates.empty())
	{
		strncpy_s(g_status, "nobody else in this room runs the mod", _TRUNCATE);
		return false;
	}

	if (!SpectatorStore::SetActive(true))
	{
		strncpy_s(g_status, "watching is not supported on this game version", _TRUNCATE);
		return false;
	}

	SpectatorStore::Reset();
	SpectatorStore::Hold(true);
	g_skipVersusScreen = false;
	g_candidates.swap(candidates);
	g_host = 0;
	g_asks = 0;
	g_askedAt = 0;
	g_ackedAt = 0;

	LogRoomState("asked to watch");
	Become(State::Asking, "asking the first player");
	return true;
}

void RoomWatchViewer::Leave()
{
	g_nextMatch.Cancel();
	g_postMatchBarrier.Disarm();

	if (g_state == State::Idle)
		return;

	Stop("not watching");
}

bool RoomWatchViewer::IsBusy()
{
	return g_state != State::Idle;
}

const char* RoomWatchViewer::StatusText()
{
	return g_status;
}
