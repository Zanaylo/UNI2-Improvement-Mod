#include "Network/NetplayTick.h"

#include "Core/info.h"
#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Lobby/OpponentLog.h"
#include "Network/GgpoLogCapture.h"
#include "Network/MatchConnectSpeed.h"
#include "Network/ModHandshake.h"
#include "Network/ModPresence.h"
#include "Network/NetGate.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/NetWorker.h"
#include "Network/OnlinePatch.h"
#include "Network/OnlineTrainingBattle.h"
#include "Network/ReceiveGuard.h"
#include "Network/RoomDataGuard.h"
#include "Network/RollbackStats.h"
#include "Network/RoomPing.h"
#include "Network/RoomRoster.h"
#include "Network/RoomWatch/RoomWatch.h"
#include "Network/RoomTrace.h"
#include "Network/Spectate/Spectate.h"
#include "Network/Spectate/SpectateViewer.h"
#include "Network/SpectatorCatchUp.h"
#include "Network/VersusCatchUp.h"
#include "Network/Steam/SteamInterfaces.h"
#include "Network/Steam/SteamWatch.h"

namespace {

constexpr int kPickEveryFrames = 30;

bool g_initialized = false;
int g_frame = 0;
int g_lastPublishedPick = -2;

bool PeerVerified(uint64_t id)
{
	return ModHandshake::HeardFrom(id) || ModPresence::PeerHasMod(id) || SpectateViewer::Host() == id;
}

void WriteHeader()
{
	NetLog::Write("mod %s, game build stamp 0x%08x, supported 0x%08x, addresses %s", UNI2_IM_VERSION, GetGameBuildStamp(),
		UNI2_IM_SUPPORTED_GAME_STAMP, IsMeasuredGameBuild() ? "resolved" : "NOT resolved, online features are off");

	NetLog::Write("settings: SharePalettes %d, ShowOnlinePalettes %d, RoomRosterFix %d, RepublishPingLocation %d, "
		"AllowSpectators %d", g_settings.sharePalettes, g_settings.showOnlinePalettes,
		g_settings.roomRosterFix, g_settings.republishPingLocation, g_settings.spectateAllow);

	NetLog::Write("frame pacing settings: TimerResolution %d, PowerThrottlingOptOut %d, DisplaySync %d, "
		"HybridFrameWait %d, SkipPostPresentSleep %d, GameThreadPriority %d, PumpWait %d, "
		"PumpWaitAllInput %d, InternalResolution %d, Supersample %d, PotatoMode %d, SmoothCharacters %d",
		g_settings.timerResolution, g_settings.powerThrottlingOptOut, g_settings.displaySync,
		g_settings.hybridFrameWait, g_settings.skipPostPresentSleep, g_settings.gameThreadPriority,
		g_settings.pumpWait, g_settings.pumpWaitAllInput, g_settings.internalResolution,
		g_settings.supersample, g_settings.potatoMode, g_settings.smoothCharacters);
}

void PublishPick(bool force)
{
	const int wanted = GamePatches::ChosenIndex();

	if (!force && wanted == g_lastPublishedPick && ++g_frame % kPickEveryFrames != 0)
		return;

	g_lastPublishedPick = wanted;

	char pick[ModHandshake::kDataIdBytes] = {};
	ModHandshake::DescribeData(wanted, pick, sizeof(pick));
	ModPresence::SetPick(pick);
}

}

bool NetplayTick::Initialize()
{
	if (g_initialized)
		return true;

	WriteHeader();

	NetGate::SetPeerVerifier(&PeerVerified);

	RoomRoster::Initialize();
	RoomRoster::SetFixEnabled(g_modVals.roomRosterFix);
	RoomPing::SetEnabled(g_modVals.republishPingLocation);

	OpponentLog::Initialize();
	ModHandshake::Initialize();
	OnlineTrainingBattle::Initialize();
	Spectate::Initialize();
	RoomWatch::Initialize();
	GgpoLogCapture::SetEnabled(false);

	PublishPick(true);
	NetWorker::Start();

	g_initialized = true;
	LOG("NetplayTick: network layer up, Steam work on a separate thread");
	return true;
}

void NetplayTick::Update()
{
	NetLink::Update();
	OnlineState::Update();

	if (!g_initialized)
		return;

	if (!SteamWatch::IsRegistered() && NetLink::Current().presentSeen && SteamInterfaces::Initialize())
		SteamWatch::Register();

	PublishPick(false);
	ModHandshake::Update();
	MatchConnectSpeed::OnFrame();
	Spectate::Update();
	RoomWatch::Update();
	SpectatorCatchUp::Update();
	VersusCatchUp::Update();
	RoomTrace::Update();
	RollbackStats::Update();
	ReceiveGuard::OnFrame();
	RoomDataGuard::OnFrame();
	OnlinePatch::Update();
	OnlineTrainingBattle::OnFrame();
	OpponentLog::Update();
}

void NetplayTick::Shutdown()
{
	NetWorker::Stop();
	NetLog::Shutdown();
}
