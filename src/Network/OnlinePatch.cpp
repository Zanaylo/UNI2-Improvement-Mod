#include "Network/OnlinePatch.h"

#include "Core/logger.h"
#include "Core/Text/Language.h"
#include "Game/Battle/BattleDataReload.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Engine/GameState.h"
#include "Game/Lobby/RoomSeat.h"
#include "Network/MatchKind.h"
#include "Network/ModHandshake.h"
#include "Network/ModPresence.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/OnlineContext.h"
#include "Network/Spectate/SpectateViewer.h"
#include "Overlay/Hud/Toast.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr int kEveryFrames = 30;
constexpr int kOfflineChecks = 10;
constexpr int kUnloadChecks = 3;
constexpr int kUndecided = -2;
constexpr int kInstalled = -1;

int g_frame = 0;
int g_offlineChecks = 0;
int g_unloadChecks = 0;
uint64_t g_lastPeer = 0;
int g_warnedTarget = kUndecided;
char g_warnedFiles[ModHandshake::kDataIdBytes] = "";
bool g_unsupportedLogged = false;
bool g_blockedLogged = false;

char g_status[192] = "offline";

struct Decision
{
	int target;
	const char* why;
	bool settled;
};

struct Side
{
	bool known;
	char data[ModHandshake::kDataIdBytes];
};

Side With(const char* data)
{
	Side side = { !ModHandshake::IsPending(data), {} };
	strncpy_s(side.data, data, _TRUNCATE);
	return side;
}

bool IsPlaying()
{
	const NetLink::Snapshot& link = NetLink::Current();

	return NetLink::HasPeer() && link.backend != NetLink::Backend_Spectator && !link.customSpectator;
}

Side SideOf(uint64_t id, const Side& own)
{
	if (ModPresence::IsSelf(id))
		return own;

	if (NetLink::HasPeer() && NetLink::Peer() == id && ModHandshake::GetPeerState() == ModHandshake::Peer_Modded)
		return With(ModHandshake::PeerWanted());

	ModPresence::Member member = {};

	if (!ModPresence::FindMember(id, member))
		return {};

	return With(member.hasMod && member.pick[0] != '\0' ? member.pick : ModHandshake::kInstalled);
}

Decision Different(const Side& own, const Side& other)
{
	if (!ModHandshake::SamePatchName(own.data, other.data))
		return { kInstalled, "the two players did not pick the same patch", false };

	if (_stricmp(g_warnedFiles, other.data) != 0)
	{
		strncpy_s(g_warnedFiles, other.data, _TRUNCATE);
		Toast::Show(ToastKind::Warning, Tr("Patch files don't match"), "%s",
			Tr("You and the other player picked the same patch, but the files are different. "
				"Update the mod and its patches on both sides."));
		NetLog::Write("online patch: same patch, other files. Here %s, there %s", own.data, other.data);
	}

	return { kInstalled, "the patch files of the two players are different", false };
}

Decision ForMatch(const Side& one, const Side& other, const Side& own)
{
	if (!one.known || !other.known)
		return { kUndecided, "waiting to know both players' patches", false };

	if (_stricmp(one.data, other.data) != 0)
	{
		if (_stricmp(one.data, own.data) == 0)
			return Different(own, other);

		if (_stricmp(other.data, own.data) == 0)
			return Different(own, one);

		return { kInstalled, "the two players did not pick the same patch", false };
	}

	const int index = _stricmp(one.data, own.data) == 0 ? GamePatches::ChosenIndex() :
		ModHandshake::IndexOfData(one.data);

	if (index == ModHandshake::kDataPending)
		return { kUndecided, "reading the patch files", false };

	if (index == ModHandshake::kNoData)
		return { kInstalled, "you do not have the patch of this match", false };

	return { index, "both players picked it", true };
}

Decision ForRoom(const Side& own)
{
	const int wanted = GamePatches::ChosenIndex();

	if (wanted < 0)
		return { kInstalled, "no patch picked", true };

	const int size = ModPresence::RoomSize();

	if (size == 0)
		return { kUndecided, "waiting for the room's member list", false };

	bool alone = true;
	bool waiting = false;
	Side sameName = {};

	for (int i = 0; i < size; ++i)
	{
		ModPresence::Member member = {};

		if (!ModPresence::MemberAt(i, member) || ModPresence::IsSelf(member.id))
			continue;

		alone = false;

		const Side other = SideOf(member.id, own);

		if (!own.known || !other.known)
		{
			waiting = true;
			continue;
		}

		if (_stricmp(other.data, own.data) == 0)
			return { wanted, "someone in the room picked the same patch", true };

		if (ModHandshake::SamePatchName(own.data, other.data))
			sameName = other;
	}

	if (alone)
		return { wanted, "waiting for another player", true };

	if (waiting)
		return { kUndecided, "reading the patch files", false };

	if (sameName.known)
		return Different(own, sameName);

	return { kInstalled, "nobody else in the room picked this patch", false };
}

Decision Decide()
{
	// The room is briefly unknown while a player match loads, and unloading there would split the two games.
	if (!MatchKind::IsKnown() && NetLink::InSession())
		return { kUndecided, "", false };

	if (MatchKind::Classify() != MatchKind::Kind_PlayerMatch)
		return { kInstalled, "ranked, casual or no room", true };

	char picked[ModHandshake::kDataIdBytes] = {};
	ModHandshake::DescribeData(GamePatches::ChosenIndex(), picked, sizeof(picked));
	const Side own = With(picked);

	if (IsPlaying())
		return ForMatch(own, SideOf(NetLink::Peer(), own), own);

	const uint64_t first = RoomSeat::SeatedSteamId(0);
	const uint64_t second = RoomSeat::SeatedSteamId(1);

	if (first != 0 && second != 0)
		return ForMatch(SideOf(first, own), SideOf(second, own), own);

	return ForRoom(own);
}

bool HasSettled(const Decision& decision)
{
	if (decision.settled || decision.target != kInstalled || NetLink::InSession())
	{
		g_unloadChecks = 0;
		return true;
	}

	return ++g_unloadChecks >= kUnloadChecks;
}

void WarnInMatch(const Decision& decision)
{
	if (g_warnedTarget == decision.target)
		return;

	g_warnedTarget = decision.target;

	sprintf_s(g_status, "this match is on the wrong patch: %s", decision.why);
	NetLog::Write("online patch: %s", g_status);
}

void LogBlocked(const Decision& decision)
{
	if (g_blockedLogged)
		return;

	g_blockedLogged = true;
	NetLog::Write("online patch: the switch waits for the game to finish loading, %s", decision.why);
}

void Apply(const Decision& decision)
{
	if (decision.target == kUndecided)
	{
		if (decision.why[0] != '\0')
			sprintf_s(g_status, "%s", decision.why);

		return;
	}

	if (decision.target == GamePatches::BootIndex())
	{
		if (decision.why[0] != '\0')
			sprintf_s(g_status, "%s", decision.why);

		return;
	}

	// The fighters load before the match connection opens, so a switch from here on mixes two versions' scripts.
	if (GameState::IsInMatch() || GameState::IsInBattleScene())
	{
		WarnInMatch(decision);
		return;
	}

	if (!BattleDataReload::CanRunNow())
	{
		LogBlocked(decision);
		return;
	}

	g_warnedTarget = kUndecided;
	g_blockedLogged = false;

	NetLog::Write("online patch: switching data%s, %s", NetLink::InSession() ? " with a match connection open" : "",
		decision.why);
	GamePatches::SwitchTables(decision.target, decision.why);
	sprintf_s(g_status, "%s", decision.why);
}

Decision Offline()
{
	if (GameState::IsTrainingBattle())
		return { GamePatches::ChosenIndex(), "training uses the patch you picked", true };

	return { GamePatches::HomeIndex(), "back offline", true };
}

bool PeerChanged()
{
	const uint64_t peer = NetLink::HasPeer() ? NetLink::Peer() : 0;

	if (peer == g_lastPeer)
		return false;

	g_lastPeer = peer;
	return peer != 0;
}

bool Supported()
{
	if (BattleDataReload::IsSupported())
		return true;

	if (g_unsupportedLogged)
		return false;

	g_unsupportedLogged = true;
	strncpy_s(g_status, "patch switching does not support this game version", _TRUNCATE);
	LOG("OnlinePatch: %s", g_status);
	return false;
}

}

void OnlinePatch::Update()
{
	const bool due = ++g_frame % kEveryFrames == 0;

	if (!PeerChanged() && !due)
		return;

	if (!OnlineContext::IsActive() && GamePatches::HomeIndex() < 0 && GamePatches::BootIndex() < 0 &&
		GamePatches::ChosenIndex() < 0)
	{
		strncpy_s(g_status, "offline", _TRUNCATE);
		return;
	}

	if (!Supported() || SpectateViewer::HoldsPatch())
		return;

	if (OnlineContext::IsActive())
	{
		g_offlineChecks = 0;
		const Decision decision = Decide();

		if (HasSettled(decision))
			Apply(decision);

		return;
	}

	if (++g_offlineChecks < kOfflineChecks)
		return;

	Apply(Offline());
}

const char* OnlinePatch::GetStatusText()
{
	return g_status;
}
