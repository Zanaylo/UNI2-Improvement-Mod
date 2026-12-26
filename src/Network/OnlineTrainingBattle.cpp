#include "Network/OnlineTrainingBattle.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Lobby/RoomSeat.h"
#include "Game/Menus/MenuCursorColour.h"
#include "Game/Menus/TrainingMenu.h"
#include "Game/Menus/TrainingMenuPages.h"
#include "Game/Stages/OnlineStage.h"
#include "Hooks/GameHook.h"
#include "Network/ModChannel.h"
#include "Network/ModHandshake.h"
#include "Network/ModPresence.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/OnlineTrainingCommandQueue.h"
#include "Network/OnlineTrainingMenuShare.h"
#include "Network/OnlineTrainingMenuSync.h"
#include "Network/OnlineTrainingMenuView.h"
#include "Network/OnlineTrainingProtocol.h"
#include "Network/OnlineTrainingReadyRule.h"
#include "Network/OnlineTrainingRoom.h"
#include "Network/OnlineTrainingSavedState.h"
#include "Network/OnlineTrainingTimeline.h"
#include "Palette/PaletteChoice.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <ctime>

namespace {

using StartBattleFn = void(__fastcall*)(void* self, void* edx);
using TrainingResetCheckFn = int(__cdecl*)();
using BattlePauseUpdateFn = void(__cdecl*)();
using TrainingMenuTickFn = int(__cdecl*)();
using TrainingMenuCloseFn = int(__thiscall*)(void* self, int actionId);
using PollMatchPeerLossFn = int(__cdecl*)();
using RoomExtraMenuUpdateFn = void(__stdcall*)(uint32_t p1, uint32_t p2, int p3, uint32_t p4);
using AdvanceNetplayFrameRawFn = void(*)();
using VoidCdeclFn = void(__cdecl*)();
using SeedRngFn = void(__fastcall*)(void* rng, void* edx, uint32_t seed);
using SerializeStateFn = int(__stdcall*)(int mode, void* buffer, int unused);
using ClearSoundsFn = void(__thiscall*)(void* soundManager);
using ApplySettingsFn = void(__fastcall*)(int side, int unused);

constexpr uint32_t kBattleModeVersus = 1;
constexpr uint32_t kBattleModeTraining = 3;
constexpr uint32_t kResetRngSalt = 0x54524E00u;

constexpr DWORD kLobbyConfigSyncIntervalMs = 1500;
constexpr DWORD kLiveSyncRetryIntervalMs = 150;
constexpr DWORD kConfigPacketTtlMs = 2000;
constexpr int kMaxLiveSyncRetries = 12;
constexpr DWORD kQuickSelectDelayMs = 250;
constexpr DWORD kLeaveTimeoutMs = 5000;
constexpr DWORD kMenuRequestSlowMs = 1000;
constexpr int kMaxHistoryRequests = 20;
constexpr int kPadButtonCount = 32;
constexpr int kDefaultStartButton = 8;
constexpr int kSwappedStartButton = 9;
constexpr int kCommandLatchMinFrames = 3;
constexpr int kCommandLatchMaxFrames = 12;

// Item IDs passed to CTrainingMenuCS::Close (0x195b80, stored in this+0x68 before fade-out).
constexpr int kMenuItemResume = 0;
constexpr int kMenuItemRestart = 1;
constexpr int kMenuItemSaveState = 2;
constexpr int kMenuItemLoadState = 3;
constexpr int kMenuItemCharaSelect = 10;
constexpr int kMenuItemResetDefaults = 0x3d;
constexpr int kMenuItemApply = 0x42;
constexpr int kMenuItemApplyRangeFirst = 0x4e;
constexpr int kMenuItemApplyRangeLast = 0x57;
constexpr int kMenuItemExit = 0x5d;
constexpr int kMenuItemQuickSelect = 100;
constexpr int kMenuItemStage = 0x63;
constexpr int kMenuItemBgm = 0x65;
constexpr int kRandomChoice = 0;
constexpr int kMenuItemSaveStateAlt = 0x79;

constexpr uintptr_t kTrainingDummyStance = 0x87a9d0;
constexpr uintptr_t kTrainingGuard = 0x87a9d4;
constexpr uintptr_t kTrainingGuardTiming = 0x87a9d8;
constexpr uintptr_t kTrainingLifeRefreshMode = 0x87a9e0;
constexpr uintptr_t kTrainingHpP1 = 0x87a9e4;
constexpr uintptr_t kTrainingHpP2 = 0x87a9e8;
constexpr uintptr_t kTrainingExsMode = 0x87a9ec;
constexpr uintptr_t kTrainingGrdMode = 0x87a9f0;
constexpr uintptr_t kTrainingGrdBlocks = 0x87a9f4;
constexpr uintptr_t kTrainingCounterHit = 0x87a9f8;
constexpr uintptr_t kTrainingVorpalRecovery = 0x87a9fc;
constexpr uintptr_t kTrainingInputLag = 0x87aa20;
constexpr uintptr_t kTrainingDummyAction = 0x87aa2c;
constexpr uintptr_t kTrainingRestartOption = 0x87aa34;
constexpr uintptr_t kTrainingGrdCycle = 0x87aa38;
constexpr uintptr_t kTrainingVorpalAuto = 0x87aa3c;
constexpr uintptr_t kTrainingP1GrdStart = 0x87aa40;
constexpr uintptr_t kTrainingP2GrdStart = 0x87aa44;
constexpr uintptr_t kTrainingP1CharaGauge = 0x87aa48;
constexpr uintptr_t kTrainingP2CharaGauge = 0x87aa4c;
constexpr uintptr_t kTrainingDummyReversalA = 0x87aa50;
constexpr uintptr_t kTrainingDummyReversalB = 0x87aa54;
constexpr uintptr_t kTrainingExtraOptionsBase = 0x87aa58;
constexpr int kTrainingExtraOptionsCount = 20;
constexpr uintptr_t kTrainingCharaGauge = kTrainingExtraOptionsBase;
constexpr uintptr_t kTrainingTauntVoice = kTrainingExtraOptionsBase + 8;
constexpr uintptr_t kTrainingTimingBase = 0x87aaac;
constexpr int kTrainingTimingCount = 5;
constexpr uintptr_t kTrainingExtraFlagA = 0x87ad38;
constexpr uintptr_t kTrainingExtraFlagB = 0x87ad40;

constexpr uintptr_t kPadDpadOffset = 0x08;
constexpr uintptr_t kPadButtonsOffset = 0x0c;
constexpr uintptr_t kPadStickOffset = 0x2c;
constexpr uintptr_t kKeyHeldUpOffset = 0x00;
constexpr uintptr_t kKeyHeldRightOffset = 0x09;
constexpr uintptr_t kKeyHeldDownOffset = 0x12;
constexpr uintptr_t kKeyHeldLeftOffset = 0x1b;

struct MenuSetting
{
	int item;
	uint32_t OnlineTrainingProtocol::TrainingConfig::* setting;
};

constexpr MenuSetting kMenuSettings[] = {
	{ 0x0b, &OnlineTrainingProtocol::TrainingConfig::lifeRefreshMode },
	{ 0x0c, &OnlineTrainingProtocol::TrainingConfig::hpP1 },
	{ 0x0d, &OnlineTrainingProtocol::TrainingConfig::hpP2 },
	{ 0x0e, &OnlineTrainingProtocol::TrainingConfig::exsMode },
	{ 0x0f, &OnlineTrainingProtocol::TrainingConfig::grdMode },
	{ 0x11, &OnlineTrainingProtocol::TrainingConfig::grdBlocks },
	{ 0x12, &OnlineTrainingProtocol::TrainingConfig::counterHit },
	{ 0x43, &OnlineTrainingProtocol::TrainingConfig::grdCycle },
	{ 0x10, &OnlineTrainingProtocol::TrainingConfig::vorpalAuto },
	{ 0x44, &OnlineTrainingProtocol::TrainingConfig::p1GrdStart },
	{ 0x45, &OnlineTrainingProtocol::TrainingConfig::p2GrdStart },
	{ 0x29, &OnlineTrainingProtocol::TrainingConfig::charaGauge },
	{ 0x2b, &OnlineTrainingProtocol::TrainingConfig::tauntVoice },
};
static_assert(sizeof(kMenuSettings) / sizeof(kMenuSettings[0]) ==
	sizeof(OnlineTrainingProtocol::TrainingConfig) / sizeof(uint32_t), "every setting has a row in the menu");

struct PickedScene
{
	bool hasStage;
	bool hasBgm;
	int stage;
	int bgm;
};

struct StagedConfig
{
	bool valid;
	uint16_t revision;
	OnlineTrainingProtocol::TrainingConfig config;
};

struct StagedQuickSelect
{
	bool valid;
	uint16_t revision;
	OnlineTrainingProtocol::QuickSelectConfig select;
};

struct PendingQuickSelect
{
	bool active;
	int side;
	DWORD requestedMs;
	OnlineTrainingProtocol::TrainingConfig config;
};

GameHook<StartBattleFn> g_startBattleHook("PlayerMatchStartBattle");
GameHook<TrainingResetCheckFn> g_resetCheckHook("TrainingResetCheck");
GameHook<BattlePauseUpdateFn> g_pauseUpdateHook("BattlePauseUpdate");
GameHook<AdvanceNetplayFrameRawFn> g_advanceFrameHook("AdvanceNetplayFrame");
GameHook<RoomExtraMenuUpdateFn> g_roomExtraUpdateHook("RoomExtraMenuUpdate");
GameHook<TrainingMenuCloseFn> g_menuCloseHook("TrainingMenuClose");
GameHook<PollMatchPeerLossFn> g_peerLossHook("PollMatchPeerLoss");

std::atomic<bool> g_inOnlineTraining{ false };
std::atomic<bool> g_openTrainingMenuRequested{ false };
std::atomic<bool> g_returnToRoomRequested{ false };
std::atomic<bool> g_peerLost{ false };
bool g_leavingToRoom = false;
DWORD g_leavingSinceMs = 0;
std::atomic<int> g_uiQueuedCmd{ 0 };
bool g_channelRegistered = false;
bool g_prevFn1Down = false;
bool g_prevFn2Down = false;
bool g_prevStartDown = false;
bool g_menuOpen = false;
bool g_menuJustOpened = false;
bool g_pendingQuickSelectCapture = false;

OnlineTrainingProtocol::Command g_latchedCmd = OnlineTrainingProtocol::Command::None;
int32_t g_latchedAtFrame = -1;
std::atomic<bool> g_latchedCmdObserved{ false };
OnlineTrainingCommandQueue g_commands;

uint64_t g_syncedConfigLobby = 0;
uint16_t g_syncedConfigRevision = 0;
OnlineTrainingProtocol::TrainingConfig g_syncedConfig = OnlineTrainingProtocol::CanonicalDefaults();
bool g_hasBroadcastConfig = false;
OnlineTrainingProtocol::TrainingConfig g_lastBroadcastConfig = {};
DWORD g_lastConfigBroadcastMs = 0;
uint64_t g_lastTrackedLobby = 0;

OnlineTrainingProtocol::TrainingConfig g_activeSimConfig = OnlineTrainingProtocol::CanonicalDefaults();
OnlineTrainingProtocol::TrainingConfig g_lastAppliedToGame = OnlineTrainingProtocol::CanonicalDefaults();
OnlineTrainingMenuSync g_menuSync;
OnlineTrainingSavedState g_savedState;
PickedScene g_pickedScene = {};
StagedConfig g_stagedConfigs[2][OnlineTrainingProtocol::kConfigSlotCount] = {};
StagedQuickSelect g_stagedQuickSelect[2] = {};

uint64_t g_activePeerId = 0;
uint16_t g_outboundRevision = 0;
bool g_pendingAckActive = false;
uint16_t g_pendingAckRevision = 0;
uint8_t g_pendingAckSide = 0;
OnlineTrainingProtocol::TrainingConfig g_pendingAckConfig = {};
DWORD g_pendingAckSentMs = 0;
int g_pendingAckRetries = 0;

uint16_t g_quickSelectRevision = 0;
bool g_pendingQuickAckActive = false;
uint16_t g_pendingQuickAckRevision = 0;
uint8_t g_pendingQuickAckSide = 0;
OnlineTrainingProtocol::QuickSelectConfig g_pendingQuickAckConfig = {};
DWORD g_pendingQuickAckSentMs = 0;
int g_pendingQuickAckRetries = 0;

PendingQuickSelect g_pendingQuickSelect = {};

OnlineTrainingReadyRule g_readyRule;
OnlineTrainingTimeline::Timeline g_timeline;
OnlineTrainingTimeline::History g_history;
unsigned g_historySent = 0;
uint64_t g_historyAuthor = 0;
bool g_startFromFirstPlayer = false;
int g_historyRequestsLeft = 0;
bool g_lateStartLogged = false;
DWORD g_menuRequestedMs = 0;
DWORD g_historyRequestMs = 0;

int32_t ReadIntRva(uintptr_t rva)
{
	const uintptr_t addr = RvaToAddress(rva);
	uint32_t value = 0;
	if (addr == 0 || !TryReadDword(reinterpret_cast<const void*>(addr), value))
		return 0;

	return static_cast<int32_t>(value);
}

uint32_t ReadU32Rva(uintptr_t rva)
{
	const uintptr_t addr = RvaToAddress(rva);
	uint32_t value = 0;
	if (addr == 0 || !TryReadDword(reinterpret_cast<const void*>(addr), value))
		return 0;

	return value;
}

bool WriteU32Rva(uintptr_t rva, uint32_t value)
{
	const uintptr_t addr = RvaToAddress(rva);
	return addr != 0 && TryWriteDword(reinterpret_cast<void*>(addr), value);
}

bool WriteByteRva(uintptr_t rva, uint8_t value)
{
	const uintptr_t addr = RvaToAddress(rva);
	return addr != 0 && TryWriteMemory(reinterpret_cast<void*>(addr), &value, sizeof(value));
}

void WriteExtraByte(OnlineTrainingProtocol::Command cmd, bool menuOpen)
{
	const uintptr_t addr = RvaToAddress(GameOffsets::kNetplayInputExtraByte);
	if (addr == 0)
		return;

	uint8_t cur = 0;
	if (!TryReadMemory(&cur, reinterpret_cast<const void*>(addr), sizeof(cur)))
		return;

	const uint8_t packed = OnlineTrainingProtocol::PackExtraByte(cur, cmd, menuOpen);
	if (packed != cur)
		TryWriteMemory(reinterpret_cast<void*>(addr), &packed, sizeof(packed));
}

bool IsSpectating()
{
	return ReadIntRva(GameOffsets::kMatchLocalSide) < 0;
}

void RestartTimeline(const OnlineTrainingProtocol::TrainingConfig& startConfig)
{
	g_timeline.Restart(startConfig);
	g_lateStartLogged = false;
	WriteU32Rva(GameOffsets::kRollbackSpareWord, 0);
}

void BeginAuthoredHistory(const OnlineTrainingProtocol::TrainingConfig& startConfig)
{
	if (ReadIntRva(GameOffsets::kMatchLocalSide) != 0)
		return;

	const uint32_t now = static_cast<uint32_t>(time(nullptr));
	const uint32_t next = g_history.Epoch() + 1;
	const uint32_t epoch = static_cast<int32_t>(now - next) > 0 ? now : next;

	g_history.Begin(epoch);
	g_historySent = g_history.Added();
	g_history.Add(epoch, 0, startConfig);
}

void ResetLiveSyncState()
{
	g_menuOpen = false;
	g_menuJustOpened = false;
	g_leavingToRoom = false;
	g_peerLost.store(false);
	g_pendingQuickSelectCapture = false;
	g_historyRequestsLeft = 0;
	g_openTrainingMenuRequested.store(false);
	g_returnToRoomRequested.store(false);
	g_uiQueuedCmd.store(0);
	g_latchedCmdObserved.store(false);
	g_commands.Clear();
	g_menuSync = {};
	g_pickedScene = {};
	OnlineTrainingMenuShare::Reset();
	MenuCursorColour::Follow(false);
	g_pendingAckActive = false;
	g_pendingAckRetries = 0;
	g_outboundRevision = 0;
	g_pendingQuickAckActive = false;
	g_pendingQuickAckRetries = 0;
	g_quickSelectRevision = 0;
	g_pendingQuickSelect = {};
	memset(g_stagedConfigs, 0, sizeof(g_stagedConfigs));
	memset(g_stagedQuickSelect, 0, sizeof(g_stagedQuickSelect));
}

void ForceDestroyTrainingMenuIfOpen()
{
	if (ReadU32Rva(GameOffsets::kTrainingMenuInstance) == 0)
		return;

	const uintptr_t tickAddr = CodeSignatures::Address(GameOffsets::kFnTrainingMenuTick);
	if (tickAddr == 0)
		return;

	const uint32_t savedScene = ReadU32Rva(GameOffsets::kSceneId);
	WriteU32Rva(GameOffsets::kBattlePauseActive, 1);
	if (savedScene == GameOffsets::kSceneBattle)
		WriteU32Rva(GameOffsets::kSceneId, GameOffsets::kSceneNetwork);

	reinterpret_cast<TrainingMenuTickFn>(tickAddr)();

	if (savedScene == GameOffsets::kSceneBattle)
		WriteU32Rva(GameOffsets::kSceneId, savedScene);

	WriteU32Rva(GameOffsets::kBattlePauseActive, 0);
	WriteU32Rva(GameOffsets::kBattlePauseFlag, 0);
	WriteU32Rva(GameOffsets::kBattlePauseResumeFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingMenuOpenFlag, 0);
	WriteU32Rva(GameOffsets::kBattlePauseUiFlag, 0);
}

void ExitOnlineTraining()
{
	if (!g_inOnlineTraining.exchange(false))
		return;

	ForceDestroyTrainingMenuIfOpen();
	ResetLiveSyncState();
	g_activePeerId = 0;
	g_latchedCmd = OnlineTrainingProtocol::Command::None;
	g_latchedAtFrame = -1;
	g_prevFn1Down = false;
	g_prevFn2Down = false;
	g_prevStartDown = false;
	WriteExtraByte(OnlineTrainingProtocol::Command::None, false);
	RestartTimeline(OnlineTrainingProtocol::CanonicalDefaults());
	g_history.Clear();
	g_savedState.Forget();
	OnlineStage::ReleaseSharedStage();
	PaletteChoice::DropReloadHold();
	NetLog::Write("online training: battle ended");
}

OnlineTrainingProtocol::TrainingConfig ReadLocalTrainingConfig()
{
	OnlineTrainingProtocol::TrainingConfig raw = {};
	raw.lifeRefreshMode = ReadU32Rva(kTrainingLifeRefreshMode);
	raw.hpP1 = ReadU32Rva(kTrainingHpP1);
	raw.hpP2 = ReadU32Rva(kTrainingHpP2);
	raw.exsMode = ReadU32Rva(kTrainingExsMode);
	raw.grdMode = ReadU32Rva(kTrainingGrdMode);
	raw.grdBlocks = ReadU32Rva(kTrainingGrdBlocks);
	raw.counterHit = ReadU32Rva(kTrainingCounterHit);
	raw.grdCycle = ReadU32Rva(kTrainingGrdCycle);
	raw.vorpalAuto = ReadU32Rva(kTrainingVorpalAuto);
	raw.p1GrdStart = ReadU32Rva(kTrainingP1GrdStart);
	raw.p2GrdStart = ReadU32Rva(kTrainingP2GrdStart);
	raw.charaGauge = ReadU32Rva(kTrainingCharaGauge);
	raw.tauntVoice = ReadU32Rva(kTrainingTauntVoice);
	return OnlineTrainingProtocol::SanitizeConfig(raw);
}

OnlineTrainingProtocol::QuickSelectConfig ReadQuickSelectConfig()
{
	OnlineTrainingProtocol::QuickSelectConfig sel = {};
	sel.p1Chara = ReadIntRva(GameOffsets::kQuickSelectP1Chara);
	sel.p2Chara = ReadIntRva(GameOffsets::kQuickSelectP2Chara);
	sel.p1Color = ReadIntRva(GameOffsets::kPlayerColorP1);
	sel.p2Color = ReadIntRva(GameOffsets::kPlayerColorP2);
	sel.stageId = ReadIntRva(GameOffsets::kQuickSelectStage);
	sel.bgmId = ReadIntRva(GameOffsets::kQuickSelectBgm);
	return sel;
}

void WriteSimConfigFields(const OnlineTrainingProtocol::TrainingConfig& cfg)
{
	const OnlineTrainingProtocol::TrainingConfig clean = OnlineTrainingProtocol::SanitizeConfig(cfg);
	WriteU32Rva(kTrainingLifeRefreshMode, clean.lifeRefreshMode);
	WriteU32Rva(kTrainingHpP1, clean.hpP1);
	WriteU32Rva(kTrainingHpP2, clean.hpP2);
	WriteU32Rva(kTrainingExsMode, clean.exsMode);
	WriteU32Rva(kTrainingGrdMode, clean.grdMode);
	WriteU32Rva(kTrainingGrdBlocks, clean.grdBlocks);
	WriteU32Rva(kTrainingCounterHit, clean.counterHit);
	WriteU32Rva(kTrainingGrdCycle, clean.grdCycle);
	WriteU32Rva(kTrainingVorpalAuto, clean.vorpalAuto);
	WriteU32Rva(kTrainingP1GrdStart, clean.p1GrdStart);
	WriteU32Rva(kTrainingP2GrdStart, clean.p2GrdStart);
	WriteU32Rva(kTrainingCharaGauge, clean.charaGauge);
	WriteU32Rva(kTrainingTauntVoice, clean.tauntVoice);
}

OnlineTrainingProtocol::TrainingConfig ReadMenuConfig(void* menu, const OnlineTrainingProtocol::TrainingConfig& known)
{
	OnlineTrainingProtocol::TrainingConfig cfg = known;

	for (const MenuSetting& row : kMenuSettings)
	{
		int value = 0;
		if (TrainingMenu::ReadChoice(menu, row.item, value))
			cfg.*row.setting = static_cast<uint32_t>(value);
	}

	return OnlineTrainingProtocol::SanitizeConfig(cfg);
}

void WriteMenuConfig(void* menu, const OnlineTrainingProtocol::TrainingConfig& cfg)
{
	for (const MenuSetting& row : kMenuSettings)
		TrainingMenu::WriteChoice(menu, row.item, static_cast<int>(cfg.*row.setting));
}

bool PickScene(void* menu, int item, int& value)
{
	return TrainingMenu::ReadChoice(menu, item, value) &&
		(value != kRandomChoice || TrainingMenu::PickRandomChoice(menu, item, value));
}

void ReadHudOverlays(uint32_t (&out)[OnlineTrainingSavedState::kObjects])
{
	static_assert(OnlineTrainingSavedState::kObjects == GameOffsets::kHudOverlaySlotCount, "one address per overlay");

	for (int i = 0; i < OnlineTrainingSavedState::kObjects; ++i)
		out[i] = ReadU32Rva(GameOffsets::kHudOverlaySlots + static_cast<uintptr_t>(i) * sizeof(uint32_t));
}

void ForgetSavedState()
{
	g_savedState.Forget();
	WriteU32Rva(GameOffsets::kTrainingSaveStateValid, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStatePending, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStateCommand, 0);
}

bool HasSyncedState()
{
	return g_savedState.Exists() && ReadU32Rva(GameOffsets::kTrainingSaveStateValid) != 0;
}

void EnforceOnlineTrainingInvariants()
{
	WriteU32Rva(GameOffsets::kPlayerSideIndex, 0);
	WriteU32Rva(GameOffsets::kEnemyStatus, GameOffsets::kEnemyStatusController);
	WriteU32Rva(GameOffsets::kTrainingPadPromptFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingBattleSpeed, 0);
	WriteU32Rva(kTrainingDummyStance, 0);
	WriteU32Rva(kTrainingGuard, 0);
	WriteU32Rva(kTrainingGuardTiming, 0);
	WriteU32Rva(kTrainingVorpalRecovery, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockAllRecovery, 0xFFFFFFFFu);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockThrowRecovery, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockAirRecovery, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockDownRecovery, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockQuickRecovery, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + 0x54, 0);
	WriteU32Rva(kTrainingInputLag, 0);
	WriteU32Rva(kTrainingDummyAction, 0);
	WriteU32Rva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockDummyRecType, 0);
	WriteU32Rva(kTrainingRestartOption, 0);
	WriteU32Rva(kTrainingP1CharaGauge, 0);
	WriteU32Rva(kTrainingP2CharaGauge, 0);
	WriteU32Rva(kTrainingDummyReversalA, 0);
	WriteU32Rva(kTrainingDummyReversalB, 0);
	WriteU32Rva(kTrainingExtraFlagA, 0);
	WriteU32Rva(kTrainingExtraFlagB, 0);

	for (int i = 0; i < kTrainingExtraOptionsCount; ++i)
	{
		const uintptr_t option = kTrainingExtraOptionsBase + static_cast<uintptr_t>(i) * 4;
		if (option != kTrainingCharaGauge && option != kTrainingTauntVoice)
			WriteU32Rva(option, 0);
	}

	for (int i = 0; i < kTrainingTimingCount; ++i)
		WriteU32Rva(kTrainingTimingBase + static_cast<uintptr_t>(i) * 4, 0);
}

void ApplyInitialTrainingConfig(const OnlineTrainingProtocol::TrainingConfig& cfg)
{
	const OnlineTrainingProtocol::TrainingConfig clean = OnlineTrainingProtocol::SanitizeConfig(cfg);
	WriteU32Rva(GameOffsets::kBattleMode, kBattleModeTraining);
	WriteU32Rva(GameOffsets::kReplayTakeState, 0);
	WriteU32Rva(GameOffsets::kTrainingRestartActive, 0);
	WriteU32Rva(GameOffsets::kTrainingLifeRefresh, 0);
	EnforceOnlineTrainingInvariants();
	WriteSimConfigFields(clean);

	g_activeSimConfig = clean;
	g_lastAppliedToGame = clean;
	g_menuSync.Open(clean);
}

OnlineTrainingProtocol::ConfigPacket BuildConfigPacket(uint8_t msgType, uint8_t authorSide, uint64_t lobbyId,
	uint16_t revision, const OnlineTrainingProtocol::TrainingConfig& cfg)
{
	OnlineTrainingProtocol::ConfigPacket pkt = {};
	pkt.header.magic = ModChannel::kMagic;
	pkt.header.version = OnlineTrainingProtocol::kPacketVersion;
	pkt.header.kind = ModChannel::kKindOnlineTraining;
	pkt.msgType = msgType;
	pkt.authorSide = authorSide;
	pkt.revision = revision;
	pkt.lobbyId = lobbyId;
	pkt.config = OnlineTrainingProtocol::SanitizeConfig(cfg);
	pkt.checksum = OnlineTrainingProtocol::ComputeChecksum(pkt.lobbyId, pkt.revision, pkt.config);
	return pkt;
}

OnlineTrainingProtocol::QuickSelectPacket BuildQuickSelectPacket(uint8_t msgType, uint8_t authorSide, uint64_t lobbyId,
	uint16_t revision, const OnlineTrainingProtocol::QuickSelectConfig& sel)
{
	OnlineTrainingProtocol::QuickSelectPacket pkt = {};
	pkt.header.magic = ModChannel::kMagic;
	pkt.header.version = OnlineTrainingProtocol::kPacketVersion;
	pkt.header.kind = ModChannel::kKindOnlineTraining;
	pkt.msgType = msgType;
	pkt.authorSide = authorSide;
	pkt.revision = revision;
	pkt.lobbyId = lobbyId;
	pkt.select = sel;
	pkt.checksum = OnlineTrainingProtocol::ComputeQuickSelectChecksum(pkt.lobbyId, pkt.revision, pkt.select);
	return pkt;
}

void BroadcastToPeerAndRoom(const void* data, int size, const char* label)
{
	const uint64_t localId = OnlineTrainingRoom::LocalSteamId();
	bool sentToPeer = false;

	if (g_activePeerId != 0 && g_activePeerId != localId)
	{
		ModChannel::SendDirectTo(g_activePeerId, data, size, kConfigPacketTtlMs, label);
		sentToPeer = true;
	}

	const int count = ModPresence::RoomSize();
	for (int i = 0; i < count; ++i)
	{
		ModPresence::Member member = {};
		if (!ModPresence::MemberAt(i, member) || !member.hasMod || member.id == 0 || member.id == localId)
			continue;

		if (sentToPeer && member.id == g_activePeerId)
			continue;

		ModChannel::SendDirectTo(member.id, data, size, kConfigPacketTtlMs, label);
	}
}

bool IsMatchPlayer(uint64_t steamId)
{
	return steamId != 0 && (steamId == RoomSeat::SeatedSteamId(0) || steamId == RoomSeat::SeatedSteamId(1));
}

OnlineTrainingProtocol::HistoryPacket BuildHistoryPacket(uint64_t lobby, uint32_t epoch,
	const OnlineTrainingTimeline::History::Entry& entry)
{
	OnlineTrainingProtocol::HistoryPacket pkt = {};
	pkt.header = { ModChannel::kMagic, OnlineTrainingProtocol::kPacketVersion, ModChannel::kKindOnlineTraining };
	pkt.msgType = OnlineTrainingProtocol::kMsgHistoryEntry;
	pkt.lobbyId = lobby;
	pkt.epoch = epoch;
	pkt.frame = entry.frame;
	pkt.config = entry.config;
	pkt.checksum = OnlineTrainingProtocol::ComputeHistoryChecksum(pkt);
	return pkt;
}

void SendNewHistory()
{
	const unsigned waiting = g_history.Added() - g_historySent;
	const uint64_t lobby = NetLink::Lobby();
	if (waiting == 0 || lobby == 0 || ReadIntRva(GameOffsets::kMatchLocalSide) != 0)
		return;

	const int count = g_history.Count();
	const int first = waiting < static_cast<unsigned>(count) ? count - static_cast<int>(waiting) : 0;
	for (int i = first; i < count; ++i)
	{
		const OnlineTrainingProtocol::HistoryPacket pkt = BuildHistoryPacket(lobby, g_history.Epoch(), g_history.At(i));
		BroadcastToPeerAndRoom(&pkt, static_cast<int>(sizeof(pkt)), "online training history");
	}

	g_historySent = g_history.Added();
}

void AnswerHistoryRequest(uint64_t lobby, uint64_t to)
{
	if (!g_inOnlineTraining.load() || ReadIntRva(GameOffsets::kMatchLocalSide) != 0)
		return;

	for (int i = 0; i < g_history.Count(); ++i)
	{
		const OnlineTrainingProtocol::HistoryPacket pkt = BuildHistoryPacket(lobby, g_history.Epoch(), g_history.At(i));
		ModChannel::SendDirectTo(to, &pkt, static_cast<int>(sizeof(pkt)), kConfigPacketTtlMs, "online training history");
	}
}

void RequestHistoryIfMissing(DWORD now)
{
	OnlineTrainingProtocol::TrainingConfig start = {};
	const uint64_t lobby = NetLink::Lobby();
	if (g_historyRequestsLeft <= 0 || lobby == 0 || now - g_historyRequestMs < kLiveSyncRetryIntervalMs)
		return;

	if (g_history.Find(0, start))
	{
		g_historyRequestsLeft = 0;
		return;
	}

	--g_historyRequestsLeft;
	g_historyRequestMs = now;

	OnlineTrainingProtocol::HistoryRequest pkt = {};
	pkt.header = { ModChannel::kMagic, OnlineTrainingProtocol::kPacketVersion, ModChannel::kKindOnlineTraining };
	pkt.msgType = OnlineTrainingProtocol::kMsgHistoryRequest;
	pkt.lobbyId = lobby;

	for (int seat = 0; seat < 2; ++seat)
	{
		if (const uint64_t player = RoomSeat::SeatedSteamId(seat); player != 0)
			ModChannel::SendDirectTo(player, &pkt, static_cast<int>(sizeof(pkt)), kConfigPacketTtlMs,
				"online training history request");
	}
}

void SendLiveConfigPacket(uint8_t authorSide, uint16_t revision, const OnlineTrainingProtocol::TrainingConfig& cfg)
{
	const uint64_t lobby = NetLink::Lobby();
	if (lobby == 0)
		return;

	const OnlineTrainingProtocol::ConfigPacket pkt = BuildConfigPacket(
		OnlineTrainingProtocol::kMsgLiveConfig, authorSide, lobby, revision, cfg);
	BroadcastToPeerAndRoom(&pkt, static_cast<int>(sizeof(pkt)), "online training live cfg");
}

void SendQuickSelectPacket(uint8_t authorSide, uint16_t revision, const OnlineTrainingProtocol::QuickSelectConfig& sel)
{
	const uint64_t lobby = NetLink::Lobby();
	if (lobby == 0)
		return;

	const OnlineTrainingProtocol::QuickSelectPacket pkt = BuildQuickSelectPacket(
		OnlineTrainingProtocol::kMsgQuickSelect, authorSide, lobby, revision, sel);
	BroadcastToPeerAndRoom(&pkt, static_cast<int>(sizeof(pkt)), "online training quick select");
}

void BeginLiveConfigSync(int localSide, const OnlineTrainingProtocol::TrainingConfig& newCfg)
{
	if (localSide != 0 && localSide != 1)
		return;

	const OnlineTrainingProtocol::TrainingConfig clean = OnlineTrainingProtocol::SanitizeConfig(newCfg);
	++g_outboundRevision;
	const int slot = g_outboundRevision & OnlineTrainingProtocol::kConfigSlotMask;

	g_stagedConfigs[localSide][slot] = { true, g_outboundRevision, clean };
	g_pendingAckActive = true;
	g_pendingAckRevision = g_outboundRevision;
	g_pendingAckSide = static_cast<uint8_t>(localSide);
	g_pendingAckConfig = clean;
	g_pendingAckSentMs = GetTickCount();
	g_pendingAckRetries = 0;

	SendLiveConfigPacket(g_pendingAckSide, g_pendingAckRevision, clean);
}

void BeginQuickSelectSync(int localSide, const OnlineTrainingProtocol::QuickSelectConfig& sel)
{
	if (localSide != 0 && localSide != 1)
		return;

	if (sel.p1Chara < 0 || sel.p2Chara < 0 || sel.stageId < 0)
		return;

	++g_quickSelectRevision;
	g_stagedQuickSelect[localSide] = { true, g_quickSelectRevision, sel };
	g_pendingQuickAckActive = true;
	g_pendingQuickAckRevision = g_quickSelectRevision;
	g_pendingQuickAckSide = static_cast<uint8_t>(localSide);
	g_pendingQuickAckConfig = sel;
	g_pendingQuickAckSentMs = GetTickCount();
	g_pendingQuickAckRetries = 0;

	SendQuickSelectPacket(g_pendingQuickAckSide, g_pendingQuickAckRevision, sel);
	NetLog::Write("online training: quick select requested (p1=%d p2=%d stage=%d bgm=%d)",
		sel.p1Chara, sel.p2Chara, sel.stageId, sel.bgmId);
}

void OnTrainingPacket(const uint8_t* data, int size, uint64_t from)
{
	if (data == nullptr || from == 0)
		return;

	const uint64_t lobby = NetLink::Lobby();
	if (lobby == 0)
		return;

	if (OnlineTrainingMenuView::IsView(data, size))
	{
		if (g_inOnlineTraining.load() && from == g_activePeerId)
			OnlineTrainingMenuShare::Receive(data, size, lobby);
		return;
	}

	if (size == static_cast<int>(sizeof(OnlineTrainingProtocol::HistoryRequest)))
	{
		OnlineTrainingProtocol::HistoryRequest request = {};
		memcpy(&request, data, sizeof(request));
		if (OnlineTrainingProtocol::ValidateHistoryRequest(request, lobby))
			AnswerHistoryRequest(lobby, from);
		return;
	}

	if (size == static_cast<int>(sizeof(OnlineTrainingProtocol::HistoryPacket)))
	{
		OnlineTrainingProtocol::HistoryPacket entry = {};
		memcpy(&entry, data, sizeof(entry));
		if (!OnlineTrainingProtocol::ValidateHistoryPacket(entry, lobby) || !IsMatchPlayer(from) ||
			(g_inOnlineTraining.load() && ReadIntRva(GameOffsets::kMatchLocalSide) == 0))
		{
			return;
		}

		if (entry.frame == 0 && from != g_historyAuthor)
		{
			g_history.Clear();
			g_historyAuthor = from;
		}

		g_history.Add(entry.epoch, entry.frame, OnlineTrainingProtocol::SanitizeConfig(entry.config));
		return;
	}

	if (size == static_cast<int>(sizeof(OnlineTrainingProtocol::QuickSelectPacket)))
	{
		OnlineTrainingProtocol::QuickSelectPacket qpkt = {};
		memcpy(&qpkt, data, sizeof(qpkt));
		if (!OnlineTrainingProtocol::ValidateQuickSelectPacket(qpkt, lobby))
			return;

		if (qpkt.msgType == OnlineTrainingProtocol::kMsgQuickSelect)
		{
			g_stagedQuickSelect[qpkt.authorSide] = { true, qpkt.revision, qpkt.select };
			const OnlineTrainingProtocol::QuickSelectPacket ack = BuildQuickSelectPacket(
				OnlineTrainingProtocol::kMsgQuickSelectAck, qpkt.authorSide, qpkt.lobbyId, qpkt.revision, qpkt.select);
			ModChannel::SendDirectTo(from, &ack, static_cast<int>(sizeof(ack)), kConfigPacketTtlMs,
				"online training quick ack");
			return;
		}

		if (qpkt.msgType == OnlineTrainingProtocol::kMsgQuickSelectAck)
		{
			if (!g_pendingQuickAckActive || qpkt.revision != g_pendingQuickAckRevision ||
				qpkt.authorSide != g_pendingQuickAckSide)
			{
				return;
			}

			if (g_activePeerId != 0 && from != g_activePeerId)
				return;

			g_pendingQuickAckActive = false;
			g_commands.Push(OnlineTrainingProtocol::Command::QuickSelect);
		}
		return;
	}

	if (size != static_cast<int>(sizeof(OnlineTrainingProtocol::ConfigPacket)))
		return;

	OnlineTrainingProtocol::ConfigPacket pkt = {};
	memcpy(&pkt, data, sizeof(pkt));
	if (!OnlineTrainingProtocol::ValidatePacket(pkt, lobby))
		return;

	const OnlineTrainingProtocol::TrainingConfig clean = OnlineTrainingProtocol::SanitizeConfig(pkt.config);

	if (pkt.msgType == OnlineTrainingProtocol::kMsgConfig)
	{
		g_syncedConfig = clean;
		g_syncedConfigLobby = pkt.lobbyId;
		g_syncedConfigRevision = pkt.revision;

		const OnlineTrainingProtocol::ConfigPacket ack = BuildConfigPacket(
			OnlineTrainingProtocol::kMsgConfigAck, pkt.authorSide, pkt.lobbyId, pkt.revision, clean);
		ModChannel::SendDirectTo(from, &ack, static_cast<int>(sizeof(ack)), kConfigPacketTtlMs, "online training ack");
		return;
	}

	if (pkt.msgType == OnlineTrainingProtocol::kMsgLiveConfig)
	{
		const int slot = pkt.revision & OnlineTrainingProtocol::kConfigSlotMask;
		g_stagedConfigs[pkt.authorSide][slot] = { true, pkt.revision, clean };

		const OnlineTrainingProtocol::ConfigPacket ack = BuildConfigPacket(
			OnlineTrainingProtocol::kMsgLiveConfigAck, pkt.authorSide, pkt.lobbyId, pkt.revision, clean);
		ModChannel::SendDirectTo(from, &ack, static_cast<int>(sizeof(ack)), kConfigPacketTtlMs,
			"online training live ack");
		return;
	}

	if (pkt.msgType == OnlineTrainingProtocol::kMsgLiveConfigAck)
	{
		if (!g_pendingAckActive || pkt.revision != g_pendingAckRevision || pkt.authorSide != g_pendingAckSide)
			return;

		if (g_activePeerId != 0 && from != g_activePeerId)
			return;

		g_pendingAckActive = false;
		g_commands.Push(OnlineTrainingProtocol::MakeApplyConfigCommand(
			pkt.revision & OnlineTrainingProtocol::kConfigSlotMask));
	}
}

void BroadcastOwnerConfigIfNeeded(uint64_t lobby)
{
	const uint64_t localId = OnlineTrainingRoom::LocalSteamId();
	const uint64_t ownerId = OnlineTrainingRoom::LobbyOwnerSteamId();
	if (localId == 0 || ownerId == 0 || localId != ownerId)
		return;

	const OnlineTrainingProtocol::TrainingConfig current = ReadLocalTrainingConfig();
	const bool changed = !g_hasBroadcastConfig || !OnlineTrainingProtocol::TrainingConfigEqual(current, g_lastBroadcastConfig);
	const DWORD now = GetTickCount();

	if (!changed && now - g_lastConfigBroadcastMs < kLobbyConfigSyncIntervalMs)
		return;

	g_lastConfigBroadcastMs = now;
	g_lastBroadcastConfig = current;
	g_hasBroadcastConfig = true;
	g_syncedConfig = current;
	g_syncedConfigLobby = lobby;

	if (changed)
		++g_syncedConfigRevision;

	const OnlineTrainingProtocol::ConfigPacket pkt = BuildConfigPacket(
		OnlineTrainingProtocol::kMsgConfig, 0, lobby, g_syncedConfigRevision, current);

	const int count = ModPresence::RoomSize();
	for (int i = 0; i < count; ++i)
	{
		ModPresence::Member member = {};
		if (!ModPresence::MemberAt(i, member) || !member.hasMod || member.id == 0 || member.id == localId)
			continue;

		ModChannel::SendDirectTo(member.id, &pkt, static_cast<int>(sizeof(pkt)), kConfigPacketTtlMs,
			"online training config");
	}
}

int ReadKeyboardLever(int padSlot, int lagCursor)
{
	const uintptr_t base = RvaToAddress(GameOffsets::kKeyStateHeld);
	if (base == 0 || padSlot < 0 || padSlot >= 2)
		return 0;

	const uintptr_t slot = base + static_cast<uintptr_t>(padSlot) * GameOffsets::kKeyStateBytesPerPlayer +
		static_cast<uintptr_t>(lagCursor);
	uint8_t up = 0;
	uint8_t right = 0;
	uint8_t down = 0;
	uint8_t left = 0;

	TryReadMemory(&up, reinterpret_cast<const void*>(slot + kKeyHeldUpOffset), sizeof(up));
	TryReadMemory(&right, reinterpret_cast<const void*>(slot + kKeyHeldRightOffset), sizeof(right));
	TryReadMemory(&down, reinterpret_cast<const void*>(slot + kKeyHeldDownOffset), sizeof(down));
	TryReadMemory(&left, reinterpret_cast<const void*>(slot + kKeyHeldLeftOffset), sizeof(left));

	if (up != 0)
	{
		if (right != 0)
			return 9;
		return left != 0 ? 7 : 8;
	}

	if (down != 0)
	{
		if (right != 0)
			return 3;
		return left != 0 ? 1 : 2;
	}

	if (right != 0)
		return 6;

	return left != 0 ? 4 : 0;
}

void SampleLocalTrainingControls(bool& outStartDown, bool& outFn1Down, bool& outFn2Down, int& outLever)
{
	outStartDown = false;
	outFn1Down = false;
	outFn2Down = false;
	outLever = 0;

	const int padSlot = ReadIntRva(GameOffsets::kNetplayPadSlot);
	if (padSlot < 0 || padSlot >= GameOffsets::kPadConfigSlotCount)
		return;

	const int startIdx = ReadIntRva(GameOffsets::kStartButtonSwapped) == 1
		? kSwappedStartButton
		: kDefaultStartButton;

	const uintptr_t padTable = RvaToAddress(GameOffsets::kPadStateTable);
	const uintptr_t cfgBase = RvaToAddress(GameOffsets::kPadConfigSysBase);
	if (padTable != 0 && cfgBase != 0)
	{
		const int slotsToCheck[2] = { padSlot, padSlot != 0 ? 0 : -1 };
		for (int slot : slotsToCheck)
		{
			if (slot < 0 || slot >= GameOffsets::kPadConfigSlotCount)
				continue;

			const uintptr_t padEntry = padTable + static_cast<uintptr_t>(slot) * GameOffsets::kPadStateStride;
			const uintptr_t cfgEntry = cfgBase + static_cast<uintptr_t>(slot) * GameOffsets::kPadConfigSysStride;

			int32_t fn1Idx = -1;
			int32_t fn2Idx = -1;
			TryReadMemory(&fn1Idx, reinterpret_cast<const void*>(cfgEntry + GameOffsets::kPadConfigFn1Button), sizeof(fn1Idx));
			TryReadMemory(&fn2Idx, reinterpret_cast<const void*>(cfgEntry + GameOffsets::kPadConfigFn2Button), sizeof(fn2Idx));

			uint8_t buttons[kPadButtonCount] = {};
			if (TryReadMemory(buttons, reinterpret_cast<const void*>(padEntry + kPadButtonsOffset), sizeof(buttons)))
			{
				if ((buttons[startIdx] & 1) != 0)
					outStartDown = true;

				if (fn1Idx >= 0 && fn1Idx < kPadButtonCount && (buttons[fn1Idx] & 1) != 0)
					outFn1Down = true;

				if (OnlineTrainingProtocol::IsSideSwapButton(fn1Idx, fn2Idx) && fn2Idx < kPadButtonCount &&
					(buttons[fn2Idx] & 1) != 0)
					outFn2Down = true;
			}

			if (outLever == 0)
			{
				uint8_t dpad = 0;
				uint8_t stick = 0;
				TryReadMemory(&dpad, reinterpret_cast<const void*>(padEntry + kPadDpadOffset), sizeof(dpad));
				TryReadMemory(&stick, reinterpret_cast<const void*>(padEntry + kPadStickOffset), sizeof(stick));
				outLever = dpad != 0 ? static_cast<int>(dpad) : static_cast<int>(stick);
			}
		}
	}

	const int lagCursor = ReadIntRva(GameOffsets::kKeyTriggerLagCursor);
	const uintptr_t keyHeld = RvaToAddress(GameOffsets::kKeyStateHeld);
	if (keyHeld != 0 && lagCursor >= 0 && lagCursor < 9)
	{
		const int keySlots[2] = { padSlot < 2 ? padSlot : 0, (padSlot == 1) ? 0 : -1 };
		for (int keySlot : keySlots)
		{
			if (keySlot < 0 || keySlot >= 2)
				continue;

			const uintptr_t slot = keyHeld + static_cast<uintptr_t>(keySlot) * GameOffsets::kKeyStateBytesPerPlayer +
				static_cast<uintptr_t>(lagCursor);
			uint8_t kFn1 = 0;
			uint8_t kFn2 = 0;
			TryReadMemory(&kFn1, reinterpret_cast<const void*>(slot + GameOffsets::kKeyTriggerFn1Offset), sizeof(kFn1));
			TryReadMemory(&kFn2, reinterpret_cast<const void*>(slot + GameOffsets::kKeyTriggerFn2Offset), sizeof(kFn2));

			if (kFn1 != 0)
				outFn1Down = true;
			if (kFn2 != 0)
				outFn2Down = true;

			if (outLever == 0)
				outLever = ReadKeyboardLever(keySlot, lagCursor);
		}
	}
}

void ExecuteSyncedReset(int32_t frame, int32_t posCode)
{
	const uintptr_t initRoundAddr = CodeSignatures::Address(GameOffsets::kFnInitRound);
	const uintptr_t stepStartAddr = CodeSignatures::Address(GameOffsets::kFnStepBattleStartFrame);
	if (initRoundAddr == 0 || stepStartAddr == 0)
		return;

	WriteU32Rva(GameOffsets::kTrainingRestartActive, static_cast<uint32_t>(posCode));
	WriteU32Rva(GameOffsets::kTrainingLifeRefresh, 1);
	EnforceOnlineTrainingInvariants();

	const uintptr_t seedAddr = CodeSignatures::Address(GameOffsets::kFnSeedBattleRng);
	const uintptr_t rngAddr = RvaToAddress(GameOffsets::kRandomIndex);
	if (seedAddr != 0 && rngAddr != 0)
		reinterpret_cast<SeedRngFn>(seedAddr)(reinterpret_cast<void*>(rngAddr), nullptr,
			kResetRngSalt ^ static_cast<uint32_t>(frame));

	reinterpret_cast<VoidCdeclFn>(initRoundAddr)();
	reinterpret_cast<VoidCdeclFn>(stepStartAddr)();

	EnforceOnlineTrainingInvariants();
}

void ExecuteSyncedSaveState()
{
	const uintptr_t serializeAddr = CodeSignatures::Address(GameOffsets::kFnSerializeBattleState);
	const uintptr_t bufAddr = RvaToAddress(GameOffsets::kTrainingSaveStateBuffer);
	if (serializeAddr == 0 || bufAddr == 0)
		return;

	WriteByteRva(GameOffsets::kTrainingSaveStateActiveFlag, 1);
	reinterpret_cast<SerializeStateFn>(serializeAddr)(0, reinterpret_cast<void*>(bufAddr), 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStatePending, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStateValid, 1);

	uint32_t overlays[OnlineTrainingSavedState::kObjects] = {};
	ReadHudOverlays(overlays);
	g_savedState.Saved(overlays);
	WriteByteRva(GameOffsets::kTrainingSaveStateActiveFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStateCommand, 0);
}

void ExecuteSyncedLoadState(const OnlineTrainingProtocol::TrainingConfig& activeCfg)
{
	if (!HasSyncedState())
		return;

	uint32_t overlays[OnlineTrainingSavedState::kObjects] = {};
	ReadHudOverlays(overlays);
	if (!g_savedState.MayLoad(overlays))
	{
		NetLog::Write("online training: the saved state belongs to another battle and was dropped");
		ForgetSavedState();
		return;
	}

	const uintptr_t deserializeAddr = CodeSignatures::Address(GameOffsets::kFnDeserializeBattleState);
	const uintptr_t bufAddr = RvaToAddress(GameOffsets::kTrainingSaveStateBuffer);
	if (deserializeAddr == 0 || bufAddr == 0)
		return;

	const uintptr_t clearSoundsAddr = CodeSignatures::Address(GameOffsets::kFnClearBattleSounds);
	const uintptr_t soundMgrAddr = RvaToAddress(GameOffsets::kSoundManager);
	const uintptr_t applySettingsAddr = CodeSignatures::Address(GameOffsets::kFnApplyTrainingSettings);

	WriteByteRva(GameOffsets::kTrainingSaveStateActiveFlag, 1);
	if (clearSoundsAddr != 0 && soundMgrAddr != 0)
		reinterpret_cast<ClearSoundsFn>(clearSoundsAddr)(reinterpret_cast<void*>(soundMgrAddr));

	reinterpret_cast<SerializeStateFn>(deserializeAddr)(0, reinterpret_cast<void*>(bufAddr), 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStatePending, 0);
	WriteByteRva(GameOffsets::kTrainingSaveStateActiveFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStateCommand, 0);
	WriteU32Rva(GameOffsets::kReplayTakeState, 0);
	WriteU32Rva(GameOffsets::kBattleMode, kBattleModeTraining);

	if (applySettingsAddr != 0)
		reinterpret_cast<ApplySettingsFn>(applySettingsAddr)(0, 0);

	EnforceOnlineTrainingInvariants();
	WriteSimConfigFields(activeCfg);
	g_lastAppliedToGame = activeCfg;
}

void ExecuteSyncedQuickSelect(const OnlineTrainingProtocol::QuickSelectConfig& sel,
	const OnlineTrainingProtocol::TrainingConfig& startConfig)
{
	const uintptr_t teardownAddr = CodeSignatures::Address(GameOffsets::kFnSessionTeardown);
	const uintptr_t applyQuickAddr = CodeSignatures::Address(GameOffsets::kFnApplyQuickSelect);
	if (teardownAddr == 0 || applyQuickAddr == 0)
		return;

	ForceDestroyTrainingMenuIfOpen();
	PaletteChoice::HoldForReload();
	g_menuOpen = false;
	g_menuJustOpened = false;
	g_openTrainingMenuRequested.store(false);
	g_peerLost.store(false);
	g_latchedCmd = OnlineTrainingProtocol::Command::None;
	g_latchedAtFrame = -1;
	g_commands.Clear();
	WriteExtraByte(OnlineTrainingProtocol::Command::None, false);

	reinterpret_cast<VoidCdeclFn>(teardownAddr)();

	WriteU32Rva(GameOffsets::kPlayerSideIndex, 0);
	WriteU32Rva(GameOffsets::kQuickSelectP1Chara, static_cast<uint32_t>(sel.p1Chara));
	WriteU32Rva(GameOffsets::kQuickSelectP2Chara, static_cast<uint32_t>(sel.p2Chara));
	if (sel.p1Color >= 0)
		WriteU32Rva(GameOffsets::kPlayerColorP1, static_cast<uint32_t>(sel.p1Color));
	if (sel.p2Color >= 0)
		WriteU32Rva(GameOffsets::kPlayerColorP2, static_cast<uint32_t>(sel.p2Color));
	WriteU32Rva(GameOffsets::kQuickSelectStage, static_cast<uint32_t>(OnlineStage::UseSharedStage(sel.stageId)));
	WriteU32Rva(GameOffsets::kQuickSelectBgm, static_cast<uint32_t>(sel.bgmId));

	reinterpret_cast<VoidCdeclFn>(applyQuickAddr)();

	// In a room match the battle load (0x448430) takes the music from the match block, not from the quick select.
	WriteU32Rva(GameOffsets::kBattleBgm, static_cast<uint32_t>(sel.bgmId));

	// Reset Player Match BattleStart handshake so Scene 0x0f rebuilds GGPO/GekkoNet cleanly after loading.
	WriteU32Rva(GameOffsets::kBattleStartSessionStep, 1);
	WriteU32Rva(GameOffsets::kBattleStartHandshake, 1);
	WriteU32Rva(GameOffsets::kBattleStartHandshake + 4, 0);
	WriteU32Rva(GameOffsets::kBattleStartSkipVs, 1);
	WriteU32Rva(GameOffsets::kBattleStartReloadFlag, 0);

	ForgetSavedState();
	WriteU32Rva(GameOffsets::kBattleMode, kBattleModeTraining);
	WriteU32Rva(GameOffsets::kReplayTakeState, 0);
	EnforceOnlineTrainingInvariants();

	g_activeSimConfig = startConfig;
	g_menuSync.Open(startConfig);
	g_startFromFirstPlayer = false;
	RestartTimeline(startConfig);
	BeginAuthoredHistory(startConfig);

	WriteU32Rva(GameOffsets::kSceneId, static_cast<uint32_t>(GameOffsets::kSceneRoomBattleStart));
	WriteU32Rva(GameOffsets::kSceneRequest, 1);

	NetLog::Write("online training: quick select reloading battle (p1=%d p2=%d stage=%d bgm=%d)",
		sel.p1Chara, sel.p2Chara, sel.stageId, sel.bgmId);
}

bool IsRoomOwner(uint16_t localMember)
{
	const uint16_t owner = static_cast<uint16_t>(ReadU32Rva(GameOffsets::kRoomOwner));
	return (ReadU32Rva(GameOffsets::kRoomFlags) & GameOffsets::kRoomFlagOwnerGone) == 0 &&
		localMember != GameOffsets::kRoomNoOwner && localMember == owner;
}

// The return skips the game's post-match tasks, which are what clears both seats after a normal match.
// Only the owner's copy counts: every other member takes it from the owner's room state.
void ClearReadyAfterMatch()
{
	const uint16_t localMember = static_cast<uint16_t>(ReadU32Rva(GameOffsets::kRoomLocalMember));
	if (!g_readyRule.ShouldClear(OnlineTrainingRoom::IsTrainingRoom(), IsRoomOwner(localMember),
		ReadIntRva(GameOffsets::kRoomTaskState)))
		return;

	const uintptr_t broadcastAddr = CodeSignatures::Address(GameOffsets::kFnRoomRequestStateBroadcast);
	if (broadcastAddr == 0)
		return;

	for (int seat = 0; seat < GameOffsets::kRoomSeats; ++seat)
		WriteByteRva(GameOffsets::kRoomSeatReady + seat, 0);

	reinterpret_cast<VoidCdeclFn>(broadcastAddr)();
	NetLog::Write("online training: both players are back to not ready");
}

// Same writes as the game's own "return to room" (0x3c8160, item 10). The other player's game leaves the
// lobby on its own when the session drops, so both sides take this path instead.
bool LeaveToRoom(const char* why)
{
	const uintptr_t announceAddr = CodeSignatures::Address(GameOffsets::kFnAnnounceReturnToRoom);
	const uint16_t localMember = static_cast<uint16_t>(ReadU32Rva(GameOffsets::kRoomLocalMember));
	if (announceAddr == 0 || localMember >= GameOffsets::kRoomMembers)
		return false;

	g_leavingToRoom = true;
	g_leavingSinceMs = GetTickCount();
	ForceDestroyTrainingMenuIfOpen();
	g_menuOpen = false;
	g_menuJustOpened = false;
	g_openTrainingMenuRequested.store(false);

	if (ReadU32Rva(GameOffsets::kRoomLeaveReason) == 0)
		WriteU32Rva(GameOffsets::kRoomLeaveReason, GameOffsets::kRoomLeaveReasonReturn);

	WriteByteRva(GameOffsets::kRoomMemberReturning + localMember * GameOffsets::kRoomMemberNetStride, 1);

	const uint8_t guest = IsRoomOwner(localMember) ? 0 : 1;
	const uint8_t hostSide = static_cast<uint8_t>(ReadU32Rva(GameOffsets::kRoomLeaveSide));
	const uint8_t options[GameOffsets::kBattleExitOptionsBytes] = {
		static_cast<uint8_t>(hostSide == 0 ? 1 : 0), 0, 0, 0, guest, 1, guest, 0 };
	WriteU32Rva(GameOffsets::kBattleExitRequest, GameOffsets::kBattleExitToRoom);
	TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kBattleExitOptions)), options, sizeof(options));

	reinterpret_cast<VoidCdeclFn>(announceAddr)();
	NetLog::Write("online training: returning to the room (%s)", why);
	return true;
}

void LeaveHiddenPage()
{
	if (!OnlineTrainingBattle::HidesGauges() ||
		ReadIntRva(GameOffsets::kTrainingMenuLastPage) != TrainingMenuPages::kGauges)
		return;

	WriteU32Rva(GameOffsets::kTrainingMenuLastPage, 0);
	WriteU32Rva(GameOffsets::kTrainingMenuLastScroll, 0);
	WriteU32Rva(GameOffsets::kTrainingMenuLastCursor, 0);
}

OnlineTrainingMenuSync::Step SyncMenu(int localSide, const OnlineTrainingProtocol::TrainingConfig& menu)
{
	const bool sending = g_pendingAckActive || g_commands.HasApplyConfig() ||
		OnlineTrainingProtocol::IsApplyConfigCommand(g_latchedCmd);
	const OnlineTrainingMenuSync::Step step = g_menuSync.Update(localSide, menu, g_activeSimConfig, GetTickCount(),
		sending);

	if (step.send)
		BeginLiveConfigSync(localSide, step.config);

	return step;
}

void SendPickedScene(int localSide)
{
	OnlineTrainingProtocol::QuickSelectConfig select = ReadQuickSelectConfig();

	if (g_pickedScene.hasStage)
		select.stageId = g_pickedScene.stage;

	if (g_pickedScene.hasBgm)
		select.bgmId = g_pickedScene.bgm;

	g_pickedScene = {};
	BeginQuickSelectSync(localSide, select);
}

void TickLiveTrainingMenu()
{
	if (ReadIntRva(GameOffsets::kRollbackResimFlag) == 2)
		return;

	const uint32_t scene = ReadU32Rva(GameOffsets::kSceneId);
	const int localSide = ReadIntRva(GameOffsets::kMatchLocalSide);
	const bool roomMenuOpen = ReadIntRva(GameOffsets::kRoomExtraMenu + GameOffsets::kRoomExtraMenuState) != 0;

	if (scene != GameOffsets::kSceneBattle || localSide < 0 || roomMenuOpen)
		return;

	const bool hasInstance = ReadU32Rva(GameOffsets::kTrainingMenuInstance) != 0;
	if (!hasInstance && g_openTrainingMenuRequested.exchange(false))
	{
		g_menuSync.Open(g_activeSimConfig);
		LeaveHiddenPage();
		g_menuOpen = true;
		g_menuJustOpened = true;
	}

	if (!g_menuOpen && !hasInstance)
		return;

	const uintptr_t tickAddr = CodeSignatures::Address(GameOffsets::kFnTrainingMenuTick);
	if (tickAddr == 0)
	{
		g_menuOpen = false;
		g_menuJustOpened = false;
		return;
	}

	// Swap draft values into 0x87a9c0 only while the native menu ticks/draws, then restore the synced
	// simulation config immediately so netplay simulation never diverges even for one frame.
	// CTrainingMenuCS reads kInputPadSlotP1 (0x5f23c4) directly, so map P2's local netplay pad slot there
	// for the duration of the tick and restore both pad slots immediately afterward.
	const uint32_t savedPadSlotP1 = ReadU32Rva(GameOffsets::kInputPadSlotP1);
	const uint32_t savedPadSlotP2 = ReadU32Rva(GameOffsets::kInputPadSlotP2);
	const uint32_t localPadSlot = ReadU32Rva(GameOffsets::kNetplayPadSlot);

	WriteSimConfigFields(g_menuSync.Menu());
	WriteU32Rva(GameOffsets::kBattlePauseActive, 1);
	WriteU32Rva(GameOffsets::kPlayerSideIndex, 0);
	WriteU32Rva(GameOffsets::kInputPadSlotP1, localPadSlot);

	if (g_menuJustOpened)
	{
		WriteU32Rva(GameOffsets::kTrainingMenuOpenerSide, 0);
		WriteU32Rva(GameOffsets::kTrainingMenuOpenFlag, 1);
		g_menuJustOpened = false;
	}

	reinterpret_cast<TrainingMenuTickFn>(tickAddr)();

	const bool menuClosedNow = ReadU32Rva(GameOffsets::kTrainingMenuInstance) == 0;
	if (hasInstance == menuClosedNow)
		NetLog::Write("online training: the menu %s", menuClosedNow ? "closed" : "opened");
	else if (!hasInstance)
		NetLog::Write("online training: the game did not open the menu");

	if (menuClosedNow)
		g_menuSync.Close(GetTickCount());

	void* const menu = TrainingMenu::LiveMenu();
	const OnlineTrainingMenuSync::Step step = SyncMenu(localSide,
		menuClosedNow ? ReadLocalTrainingConfig() : ReadMenuConfig(menu, g_menuSync.Menu()));

	if (step.refresh)
		WriteMenuConfig(menu, step.menu);

	if (menuClosedNow && g_pendingQuickSelectCapture)
	{
		g_pendingQuickSelectCapture = false;
		SendPickedScene(localSide);
	}

	WriteSimConfigFields(g_activeSimConfig);
	g_lastAppliedToGame = g_activeSimConfig;
	WriteU32Rva(GameOffsets::kInputPadSlotP1, savedPadSlotP1);
	WriteU32Rva(GameOffsets::kInputPadSlotP2, savedPadSlotP2);
	WriteU32Rva(GameOffsets::kBattlePauseActive, 0);
	WriteU32Rva(GameOffsets::kBattlePauseFlag, 0);
	WriteU32Rva(GameOffsets::kBattlePauseResumeFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingMenuOpenFlag, 0);
	WriteU32Rva(GameOffsets::kBattlePauseUiFlag, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStateCommand, 0);
	WriteU32Rva(GameOffsets::kTrainingSaveStatePending, 0);
	EnforceOnlineTrainingInvariants();

	if (menuClosedNow)
		g_menuOpen = false;
}

void __fastcall HookedPlayerMatchStartBattle(void* self, void* edx)
{
	g_startBattleHook.Original()(self, edx);

	const int matchKind = ReadIntRva(GameOffsets::kMatchKind);
	const bool roomIsTraining = OnlineTrainingRoom::IsTrainingRoom();
	const int localSide = ReadIntRva(GameOffsets::kMatchLocalSide);
	const bool isSpectator = localSide < 0;
	const int peerSeat = localSide == 0 ? 1 : 0;
	const uint64_t peerId = isSpectator ? 0 : RoomSeat::SeatedSteamId(peerSeat);
	const bool peerHasMod = peerId != 0 && (ModPresence::PeerHasMod(peerId) || ModHandshake::HeardFrom(peerId));

	if (!OnlineTrainingProtocol::ShouldActivateOnlineTraining(matchKind, GameOffsets::kMatchKindPlayer,
		roomIsTraining, isSpectator, peerHasMod))
	{
		ExitOnlineTraining();
		if (roomIsTraining && !isSpectator && !peerHasMod)
		{
			NetLog::Write("online training: fallback to versus because peer %llu does not have UNI2-IM",
				static_cast<unsigned long long>(peerId));
		}
		return;
	}

	const uint64_t lobby = NetLink::Lobby();
	const OnlineTrainingProtocol::TrainingConfig cfg = (lobby != 0 && g_syncedConfigLobby == lobby)
		? g_syncedConfig
		: OnlineTrainingProtocol::CanonicalDefaults();

	ResetLiveSyncState();
	ApplyInitialTrainingConfig(cfg);
	RestartTimeline(cfg);
	BeginAuthoredHistory(cfg);
	g_startFromFirstPlayer = localSide != 0;
	g_historyRequestsLeft = localSide != 0 ? kMaxHistoryRequests : 0;
	g_activePeerId = peerId;
	g_latchedCmd = OnlineTrainingProtocol::Command::None;
	g_latchedAtFrame = -1;
	g_prevFn1Down = false;
	g_prevFn2Down = false;
	g_prevStartDown = false;
	ForgetSavedState();
	WriteExtraByte(OnlineTrainingProtocol::Command::None, false);
	g_inOnlineTraining.store(true);

	NetLog::Write("online training: battle activated (lobby=%llu localSide=%d spectator=%d syncedCfg=%d)",
		static_cast<unsigned long long>(lobby), localSide, isSpectator ? 1 : 0,
		(lobby != 0 && g_syncedConfigLobby == lobby) ? 1 : 0);
}

int __cdecl HookedTrainingResetCheck()
{
	if (g_inOnlineTraining.load())
		return 0;

	return g_resetCheckHook.Original()();
}

void __cdecl HookedBattlePauseUpdate()
{
	if (!g_inOnlineTraining.load())
	{
		g_pauseUpdateHook.Original()();
		return;
	}

	WriteU32Rva(GameOffsets::kBattleMode, kBattleModeVersus);
	g_pauseUpdateHook.Original()();

	if (!g_inOnlineTraining.load())
		return;

	WriteU32Rva(GameOffsets::kBattleMode, kBattleModeTraining);
	EnforceOnlineTrainingInvariants();
	TickLiveTrainingMenu();
}

void __stdcall HookedRoomExtraMenuUpdate(uint32_t p1, uint32_t p2, int p3, uint32_t p4)
{
	if (!g_inOnlineTraining.load())
	{
		g_roomExtraUpdateHook.Original()(p1, p2, p3, p4);
		return;
	}

	if (ReadU32Rva(GameOffsets::kReplayTakeState) != 0)
		WriteU32Rva(GameOffsets::kReplayTakeState, 0);

	const int localSide = ReadIntRva(GameOffsets::kMatchLocalSide);
	if (localSide < 0)
	{
		g_roomExtraUpdateHook.Original()(p1, p2, p3, p4);
		return;
	}

	const bool roomMenuOpen = ReadIntRva(GameOffsets::kRoomExtraMenu + GameOffsets::kRoomExtraMenuState) != 0;
	if (roomMenuOpen)
	{
		g_roomExtraUpdateHook.Original()(p1, p2, p3, p4);
		return;
	}

	// Passing param2=0 prevents RoomExtraMenu from intercepting Start.
	g_roomExtraUpdateHook.Original()(p1, 0, p3, p4);
}

int __fastcall HookedTrainingMenuClose(void* self, void* /*edx*/, int itemId)
{
	if (!g_inOnlineTraining.load())
		return g_menuCloseHook.Original()(self, itemId);

	if (itemId == kMenuItemResume || itemId == kMenuItemResetDefaults || itemId == kMenuItemApply ||
		(itemId >= kMenuItemApplyRangeFirst && itemId <= kMenuItemApplyRangeLast))
	{
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	if (itemId == kMenuItemRestart)
	{
		g_commands.Push(OnlineTrainingProtocol::Command::ResetCenter);
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	if (itemId == kMenuItemSaveState || itemId == kMenuItemSaveStateAlt)
	{
		g_commands.Push(OnlineTrainingProtocol::Command::SaveState);
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	if (itemId == kMenuItemLoadState)
	{
		if (HasSyncedState())
			g_commands.Push(OnlineTrainingProtocol::Command::LoadState);
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	if (itemId == kMenuItemQuickSelect)
	{
		// The game copies the picked music only when the menu closes with this action, which is swapped for a
		// plain close here. A random pick is drawn once, so both players load the same one.
		g_pendingQuickSelectCapture = true;
		g_pickedScene.hasStage = PickScene(self, kMenuItemStage, g_pickedScene.stage);
		g_pickedScene.hasBgm = PickScene(self, kMenuItemBgm, g_pickedScene.bgm);
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	if (itemId == kMenuItemExit || itemId == kMenuItemCharaSelect)
	{
		g_returnToRoomRequested.store(true);
		return g_menuCloseHook.Original()(self, kMenuItemResume);
	}

	return g_menuCloseHook.Original()(self, kMenuItemResume);
}

int __cdecl HookedPollMatchPeerLoss()
{
	const int loss = g_peerLossHook.Original()();
	if (loss == 0 || !g_inOnlineTraining.load())
		return loss;

	g_peerLost.store(true);
	return 0;
}

void PrepareStart()
{
	if (g_timeline.StartCaptured())
		return;

	OnlineTrainingProtocol::TrainingConfig start = {};
	if (g_startFromFirstPlayer && g_history.Find(0, start))
	{
		if (!OnlineTrainingProtocol::TrainingConfigEqual(start, g_timeline.Before(0)->config))
			NetLog::Write("online training: the settings of player 1 replaced the ones known here");
		g_timeline.SetStartConfig(start);
	}
	else if (g_startFromFirstPlayer)
	{
		NetLog::Write("online training: the settings of player 1 did not arrive before the first frame");
	}

	g_timeline.CaptureStart(0, ReadU32Rva(GameOffsets::kFrameCounterA));

	const OnlineTrainingProtocol::TrainingConfig& used = g_timeline.Before(0)->config;
	NetLog::Write("online training: starting with life %u/%u/%u exs %u grd mode %u blocks %u cycle %u vorpal %u start %u/%u",
		used.lifeRefreshMode, used.hpP1, used.hpP2, used.exsMode, used.grdMode, used.grdBlocks, used.grdCycle,
		used.vorpalAuto, used.p1GrdStart, used.p2GrdStart);
}

bool FindAppliedConfig(int32_t trainingFrame, int side, int slot, OnlineTrainingProtocol::TrainingConfig& out)
{
	if (IsSpectating() && g_history.Find(trainingFrame, out))
		return true;

	if (side < 0 || side > 1 || slot < 0 || slot >= OnlineTrainingProtocol::kConfigSlotCount ||
		!g_stagedConfigs[side][slot].valid)
	{
		NetLog::Write("online training: the settings applied at frame %d never arrived", trainingFrame);
		return false;
	}

	out = g_stagedConfigs[side][slot].config;
	return true;
}

void QueueQuickSelect(int side, const OnlineTrainingProtocol::TrainingConfig& config)
{
	if (IsSpectating())
	{
		g_returnToRoomRequested.store(true);
		return;
	}

	if (side < 0 || side > 1 || g_pendingQuickSelect.active || !g_stagedQuickSelect[side].valid)
		return;

	g_pendingQuickSelect = { true, side, GetTickCount(), config };
}

void RunCommand(int32_t frame, OnlineTrainingProtocol::Command cmd, int side, OnlineTrainingTimeline::Moment& now)
{
	if (OnlineTrainingProtocol::IsApplyConfigCommand(cmd))
	{
		OnlineTrainingProtocol::TrainingConfig sent = {};
		if (!FindAppliedConfig(frame, side, OnlineTrainingProtocol::ApplyConfigSlot(cmd), sent))
			return;

		const OnlineTrainingProtocol::TrainingConfig previous = now.config;
		now.config = OnlineTrainingProtocol::AllowedChange(side, sent, now.config);
		WriteSimConfigFields(now.config);
		g_lastAppliedToGame = now.config;
		WriteU32Rva(GameOffsets::kTrainingLifeRefresh, 1);

		if (ReadIntRva(GameOffsets::kMatchLocalSide) == 0)
			g_history.Add(g_history.Epoch(), frame, now.config);

		if (OnlineTrainingProtocol::RestartsRound(previous, now.config))
			ExecuteSyncedReset(frame, OnlineTrainingProtocol::ResolveResetPosition(
				OnlineTrainingProtocol::Command::ResetCenter, now.sidesInverted));
		return;
	}

	switch (cmd)
	{
	case OnlineTrainingProtocol::Command::SaveState:
		ExecuteSyncedSaveState();
		return;

	case OnlineTrainingProtocol::Command::LoadState:
		ExecuteSyncedLoadState(now.config);
		return;

	case OnlineTrainingProtocol::Command::QuickSelect:
		QueueQuickSelect(side, now.config);
		return;

	default:
		ExecuteSyncedReset(frame, OnlineTrainingProtocol::ResolveResetPosition(cmd, now.sidesInverted));
		return;
	}
}

// The training frame lives in a word the game saves with the netplay state and never reads (0x1d595e8), so it
// follows every rollback and is the same number on both machines and on spectators. The netplay frame labels are not.
int32_t RunTrainingFrame(uint32_t* inputs, uint32_t mode)
{
	if (ReadU32Rva(GameOffsets::kPlayerSideIndex) != 0)
		WriteU32Rva(GameOffsets::kPlayerSideIndex, 0);

	auto* const bytes = reinterpret_cast<const uint8_t*>(inputs);
	if (OnlineTrainingProtocol::HasMenuMask(bytes[12]))
	{
		inputs[0] = 0;
		inputs[1] = 0;
		inputs[2] = 0;
	}

	if (OnlineTrainingProtocol::HasMenuMask(bytes[28]))
	{
		inputs[4] = 0;
		inputs[5] = 0;
		inputs[6] = 0;
	}

	const int32_t frame = ReadIntRva(GameOffsets::kRollbackSpareWord);
	if (frame != 0 && !g_timeline.StartCaptured() && !g_lateStartLogged)
	{
		g_lateStartLogged = true;
		NetLog::Write("online training: the first frame seen here is %d", frame);
	}

	if (frame == 0)
	{
		PrepareStart();
		ApplyInitialTrainingConfig(g_timeline.Before(0)->config);
	}

	const OnlineTrainingTimeline::Moment* const before = g_timeline.Before(frame);
	OnlineTrainingTimeline::Moment now = before != nullptr
		? *before
		: OnlineTrainingTimeline::Moment{ false, 0, 0, OnlineTrainingProtocol::Command::None, -1, g_activeSimConfig };
	const OnlineTrainingProtocol::Command prevCmd = now.command;
	const int prevSide = now.side;

	if (before != nullptr)
	{
		WriteU32Rva(GameOffsets::kTrainingLifeRefresh, before->lifeRefresh);
		WriteU32Rva(GameOffsets::kFrameCounterA, before->frameCounter);
	}

	if (!OnlineTrainingProtocol::TrainingConfigEqual(now.config, g_lastAppliedToGame))
	{
		WriteSimConfigFields(now.config);
		g_lastAppliedToGame = now.config;
	}

	int cmdSide = -1;
	const OnlineTrainingProtocol::Command cmd = OnlineTrainingProtocol::PickSyncedCommandWithSide(
		bytes[12], bytes[28], cmdSide);

	if (mode != 2 && g_latchedCmd != OnlineTrainingProtocol::Command::None &&
		cmd == g_latchedCmd && cmdSide == ReadIntRva(GameOffsets::kMatchLocalSide))
	{
		g_latchedCmdObserved.store(true);
	}

	const bool changesSettings = OnlineTrainingProtocol::IsApplyConfigCommand(cmd);
	const bool overruled = OnlineTrainingProtocol::IsOverruled(cmdSide, frame,
		changesSettings ? now.firstPlayerSettingsFrame : now.firstPlayerCommandFrame);

	if (cmd != OnlineTrainingProtocol::Command::None && !overruled && (cmd != prevCmd || cmdSide != prevSide))
		RunCommand(frame, cmd, cmdSide, now);

	if (cmdSide == 0)
		(changesSettings ? now.firstPlayerSettingsFrame : now.firstPlayerCommandFrame) = frame;

	now.command = cmd;
	now.side = static_cast<int8_t>(cmdSide);
	g_timeline.Record(frame, now);
	WriteU32Rva(GameOffsets::kRollbackSpareWord, static_cast<uint32_t>(frame + 1));

	if (mode != 2)
		g_activeSimConfig = now.config;

	return frame;
}

void CloseTrainingFrame(int32_t frame)
{
	const OnlineTrainingTimeline::Moment* const recorded = g_timeline.Before(frame + 1);
	if (recorded == nullptr)
		return;

	OnlineTrainingTimeline::Moment closed = *recorded;
	closed.lifeRefresh = ReadU32Rva(GameOffsets::kTrainingLifeRefresh);
	closed.frameCounter = ReadU32Rva(GameOffsets::kFrameCounterA);
	g_timeline.Record(frame, closed);
}

// 0x1c09a0 uses custom convention: ecx=inputs32, [esp+4]=mode, returns eax, caller cleans stack (ret).
int __stdcall HandleAdvanceNetplayFrame(uint32_t* inputs, uint32_t mode)
{
	const bool training = g_inOnlineTraining.load() && inputs != nullptr;
	const int32_t trainingFrame = training ? RunTrainingFrame(inputs, mode) : -1;

	const uintptr_t orig = reinterpret_cast<uintptr_t>(g_advanceFrameHook.Original());
	int result = 0;
	__asm
	{
		push mode
		mov ecx, inputs
		call orig
		add esp, 4
		mov result, eax
	}

	if (training)
		CloseTrainingFrame(trainingFrame);

	return result;
}

__declspec(naked) void HookedAdvanceNetplayFrame()
{
	__asm
	{
		mov eax, [esp + 4]
		push eax
		push ecx
		call HandleAdvanceNetplayFrame
		ret
	}
}

}

bool OnlineTrainingBattle::Install()
{
	if (IsLive())
		return true;

	const bool h1 = g_startBattleHook.InstallRva(GameOffsets::kFnPlayerMatchStartBattle, &HookedPlayerMatchStartBattle);
	const bool h2 = g_resetCheckHook.InstallRva(GameOffsets::kFnTrainingResetCheck, &HookedTrainingResetCheck);
	const bool h3 = g_pauseUpdateHook.InstallRva(GameOffsets::kFnBattlePauseUpdate, &HookedBattlePauseUpdate);
	const bool h4 = g_advanceFrameHook.InstallRva(GameOffsets::kFnAdvanceNetplayFrame, &HookedAdvanceNetplayFrame);
	const bool h5 = g_roomExtraUpdateHook.InstallRva(GameOffsets::kFnRoomExtraMenuUpdate, &HookedRoomExtraMenuUpdate);
	const bool h6 = g_menuCloseHook.InstallRva(GameOffsets::kFnTrainingMenuClose, &HookedTrainingMenuClose);

	const bool h7 = g_peerLossHook.InstallRva(GameOffsets::kFnPollMatchPeerLoss, &HookedPollMatchPeerLoss);

	const bool ok = h1 && h2 && h3 && h4 && h5 && h6 && h7;
	LOG("OnlineTrainingBattle: hooks %s (start=%d reset=%d pause=%d adv=%d extra=%d close=%d loss=%d)",
		ok ? "installed" : "partially failed", h1, h2, h3, h4, h5, h6, h7);
	return ok;
}

bool OnlineTrainingBattle::IsLive()
{
	return g_startBattleHook.IsLive() && g_resetCheckHook.IsLive() &&
		g_pauseUpdateHook.IsLive() && g_advanceFrameHook.IsLive() &&
		g_roomExtraUpdateHook.IsLive() && g_menuCloseHook.IsLive() && g_peerLossHook.IsLive();
}

void OnlineTrainingBattle::Initialize()
{
	if (g_channelRegistered)
		return;

	ModChannel::Register(ModChannel::kKindOnlineTraining, &OnTrainingPacket);
	g_channelRegistered = true;
}

void OnlineTrainingBattle::OnFrame()
{
	const uint64_t lobby = NetLink::Lobby();
	if (lobby != g_lastTrackedLobby)
	{
		g_lastTrackedLobby = lobby;
		g_syncedConfigLobby = 0;
		g_hasBroadcastConfig = false;
		g_lastConfigBroadcastMs = 0;
		if (lobby == 0)
			ExitOnlineTraining();
	}

	if (lobby != 0 && !NetLink::InSession() && OnlineTrainingRoom::IsTrainingRoom())
		BroadcastOwnerConfigIfNeeded(lobby);

	ClearReadyAfterMatch();

	if (!g_inOnlineTraining.load())
		return;

	const DWORD now = GetTickCount();
	SendNewHistory();
	RequestHistoryIfMissing(now);

	const uint32_t scene = ReadU32Rva(GameOffsets::kSceneId);
	if (scene != GameOffsets::kSceneBattle && scene != static_cast<uint32_t>(GameOffsets::kSceneRoomBattleStart))
	{
		ExitOnlineTraining();
		return;
	}

	if (scene != GameOffsets::kSceneBattle)
		return;

	// The reload tears the session down, so the command needs time to reach the other player first.
	const bool peerLost = g_peerLost.exchange(false);
	if (g_pendingQuickSelect.active &&
		(peerLost || now - g_pendingQuickSelect.requestedMs >= kQuickSelectDelayMs))
	{
		const PendingQuickSelect pending = g_pendingQuickSelect;
		g_pendingQuickSelect = {};
		ExecuteSyncedQuickSelect(g_stagedQuickSelect[pending.side].select, pending.config);
		return;
	}

	if (g_leavingToRoom)
	{
		if (now - g_leavingSinceMs > kLeaveTimeoutMs)
		{
			NetLog::Write("online training: the return to the room did not start, handing the exit back to the game");
			ExitOnlineTraining();
		}
		return;
	}

	const bool returnRequested = g_returnToRoomRequested.exchange(false);
	if (peerLost || returnRequested)
	{
		if (!LeaveToRoom(returnRequested ? "asked here" : "the other player left the battle"))
			ExitOnlineTraining();
		return;
	}

	if (ReadU32Rva(GameOffsets::kReplayTakeState) != 0)
		WriteU32Rva(GameOffsets::kReplayTakeState, 0);

	const int localSide = ReadIntRva(GameOffsets::kMatchLocalSide);
	const bool roomMenuOpen = ReadIntRva(GameOffsets::kRoomExtraMenu + GameOffsets::kRoomExtraMenuState) != 0;
	if (localSide < 0 || roomMenuOpen)
	{
		g_prevStartDown = false;
		g_prevFn1Down = false;
		g_prevFn2Down = false;
		if (g_latchedCmd != OnlineTrainingProtocol::Command::None)
		{
			g_latchedCmd = OnlineTrainingProtocol::Command::None;
			WriteExtraByte(OnlineTrainingProtocol::Command::None, false);
		}
		return;
	}

	if (g_pendingAckActive && now - g_pendingAckSentMs >= kLiveSyncRetryIntervalMs)
	{
		if (++g_pendingAckRetries > kMaxLiveSyncRetries)
		{
			g_pendingAckActive = false;
		}
		else
		{
			g_pendingAckSentMs = now;
			SendLiveConfigPacket(g_pendingAckSide, g_pendingAckRevision, g_pendingAckConfig);
		}
	}

	if (g_pendingQuickAckActive && now - g_pendingQuickAckSentMs >= kLiveSyncRetryIntervalMs)
	{
		if (++g_pendingQuickAckRetries > kMaxLiveSyncRetries)
		{
			g_pendingQuickAckActive = false;
		}
		else
		{
			g_pendingQuickAckSentMs = now;
			SendQuickSelectPacket(g_pendingQuickAckSide, g_pendingQuickAckRevision, g_pendingQuickAckConfig);
		}
	}

	OnlineTrainingMenuShare::OnFrame(g_activePeerId, lobby);
	MenuCursorColour::Follow(localSide == 1 && TrainingMenu::LiveMenu() != nullptr);

	if (!g_menuOpen && ReadU32Rva(GameOffsets::kTrainingMenuInstance) == 0 && g_menuSync.IsPending(now))
		SyncMenu(localSide, g_menuSync.Menu());

	bool startDown = false;
	bool fn1Down = false;
	bool fn2Down = false;
	int lever = 0;
	SampleLocalTrainingControls(startDown, fn1Down, fn2Down, lever);

	const bool menuCurrentlyOpen = g_menuOpen || ReadU32Rva(GameOffsets::kTrainingMenuInstance) != 0;
	const int32_t curFrame = ReadIntRva(GameOffsets::kNetplayFrame);

	const int uiCmd = g_uiQueuedCmd.exchange(0);
	g_commands.Push(static_cast<OnlineTrainingProtocol::Command>(uiCmd));

	if (g_latchedCmd != OnlineTrainingProtocol::Command::None)
	{
		const int32_t elapsed = curFrame - g_latchedAtFrame;
		const bool observed = g_latchedCmdObserved.load();
		if ((observed && elapsed >= kCommandLatchMinFrames) || elapsed >= kCommandLatchMaxFrames || elapsed < 0)
		{
			g_latchedCmd = OnlineTrainingProtocol::Command::None;
			g_latchedCmdObserved.store(false);
		}
	}

	if (!menuCurrentlyOpen)
	{
		if (startDown && !g_prevStartDown && OnlineTrainingProtocol::MayOpenTrainingMenu(localSide))
		{
			g_openTrainingMenuRequested.store(true);
			g_menuRequestedMs = now;
			NetLog::Write("online training: Start asked for the menu at frame %d", curFrame);
		}
		else if (fn1Down && !g_prevFn1Down)
		{
			const int32_t restartSetting = ReadIntRva(GameOffsets::kTrainingSettingsBlock + GameOffsets::kTrainingBlockRestart);
			if ((lever == 0 || lever == 5) && restartSetting == OnlineTrainingProtocol::kRestartPosSaveState &&
				HasSyncedState())
			{
				g_latchedCmd = OnlineTrainingProtocol::Command::LoadState;
			}
			else
			{
				g_latchedCmd = OnlineTrainingProtocol::CommandFromFn1Lever(lever);
			}
			g_latchedAtFrame = curFrame;
			g_latchedCmdObserved.store(false);
		}
		else if (fn2Down && !g_prevFn2Down)
		{
			g_latchedCmd = OnlineTrainingProtocol::Command::ToggleInvertSides;
			g_latchedAtFrame = curFrame;
			g_latchedCmdObserved.store(false);
		}
	}

	if (g_menuRequestedMs != 0 && g_openTrainingMenuRequested.load() && now - g_menuRequestedMs >= kMenuRequestSlowMs)
	{
		g_menuRequestedMs = 0;
		NetLog::Write("online training: nothing opened the menu yet (resimulating=%d)",
			ReadIntRva(GameOffsets::kRollbackResimFlag));
	}

	if (g_latchedCmd == OnlineTrainingProtocol::Command::None && !g_commands.IsEmpty())
	{
		g_latchedCmd = g_commands.Pop();
		g_latchedAtFrame = curFrame;
		g_latchedCmdObserved.store(false);
	}

	g_prevStartDown = startDown;
	g_prevFn1Down = fn1Down;
	g_prevFn2Down = fn2Down;

	WriteExtraByte(g_latchedCmd, menuCurrentlyOpen || g_openTrainingMenuRequested.load());
}

bool OnlineTrainingBattle::IsActive()
{
	return g_inOnlineTraining.load();
}

bool OnlineTrainingBattle::HidesGauges()
{
	return g_inOnlineTraining.load() &&
		!OnlineTrainingProtocol::OwnsGauges(ReadIntRva(GameOffsets::kMatchLocalSide));
}

int OnlineTrainingBattle::PeerSide()
{
	const int localSide = g_inOnlineTraining.load() ? ReadIntRva(GameOffsets::kMatchLocalSide) : -1;

	return localSide == 0 || localSide == 1 ? 1 - localSide : -1;
}

bool OnlineTrainingBattle::HasSaveState()
{
	return g_inOnlineTraining.load() && HasSyncedState();
}

void OnlineTrainingBattle::RequestReset()
{
	if (g_inOnlineTraining.load())
		g_uiQueuedCmd.store(static_cast<int>(OnlineTrainingProtocol::Command::ResetCenter));
}

void OnlineTrainingBattle::RequestSaveState()
{
	if (g_inOnlineTraining.load())
		g_uiQueuedCmd.store(static_cast<int>(OnlineTrainingProtocol::Command::SaveState));
}

void OnlineTrainingBattle::RequestLoadState()
{
	if (HasSaveState())
		g_uiQueuedCmd.store(static_cast<int>(OnlineTrainingProtocol::Command::LoadState));
}

void OnlineTrainingBattle::RequestReturnToRoom()
{
	if (g_inOnlineTraining.load())
		g_returnToRoomRequested.store(true);
}

void OnlineTrainingBattle::ActivateForSpectator()
{
	if (!OnlineTrainingRoom::IsTrainingRoom())
		return;

	const uint64_t lobby = NetLink::Lobby();
	const OnlineTrainingProtocol::TrainingConfig cfg = (lobby != 0 && g_syncedConfigLobby == lobby)
		? g_syncedConfig
		: OnlineTrainingProtocol::CanonicalDefaults();

	ResetLiveSyncState();
	ApplyInitialTrainingConfig(cfg);
	RestartTimeline(cfg);
	g_startFromFirstPlayer = true;
	g_historyRequestsLeft = kMaxHistoryRequests;
	g_activePeerId = 0;
	g_latchedCmd = OnlineTrainingProtocol::Command::None;
	g_latchedAtFrame = -1;
	ForgetSavedState();
	WriteExtraByte(OnlineTrainingProtocol::Command::None, false);
	g_inOnlineTraining.store(true);

	NetLog::Write("online training: spectator battle activated (lobby=%llu syncedCfg=%d)",
		static_cast<unsigned long long>(lobby), (lobby != 0 && g_syncedConfigLobby == lobby) ? 1 : 0);
}
