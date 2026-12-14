#include "Training/Combo/ComboRunner.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/Camera.h"
#include "Game/Engine/ComboProration.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/PlayerState.h"
#include "Game/Replays/ReplayState.h"
#include "Game/Tables/FrameDataTable.h"
#include "Training/FrameStepper.h"
#include "Training/Meter/FrameMeter.h"
#include "Training/Meter/GrdWatch.h"
#include "Training/Dummy/PlayerControl.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace {

using ComboRunner::Frame;
using ComboRunner::Position;
using ComboRunner::Phase;
using ComboRunner::Request;
using ComboRunner::Status;
using ComboRunner::Step;
using ComboRunner::StepKind;

constexpr int kResetSettleTicks = 40;
constexpr int kResetCalmTicks = 8;
constexpr int kResetGiveUpTicks = 600;
constexpr int kPlaceHoldTicks = 4;
constexpr int kProbeMaxTicks = 48;
constexpr int kProbeClampTicks = 2;
constexpr int kSettleTicks = 18;
constexpr int kStartTimeoutTicks = 90;
constexpr int kReadyTimeoutTicks = 240;
constexpr int kOutGiveUpTicks = 60;
constexpr int kNoHitGiveUpTicks = 90;
constexpr int kFinishGiveUpTicks = 300;
constexpr int kCloseDistancePercent = 30;
constexpr int kCornerProbeSpanPercent = 300;
constexpr size_t kEventCapacity = 64;
constexpr size_t kInputCapacity = 1024;
constexpr uint32_t kRecoveryAll = 3;
constexpr uint32_t kQuickRecoveryOn = 1;
constexpr int kPlayers = 2;

template <typename T, size_t Capacity>
struct RingBuffer
{
	T items[Capacity] = {};
	size_t head = 0;
	size_t count = 0;

	void Push(const T& item)
	{
		const size_t tail = (head + count) % Capacity;
		items[tail] = item;

		if (count == Capacity)
			head = (head + 1) % Capacity;
		else
			++count;
	}

	int Drain(T* out, int max)
	{
		const int taken = (std::min)(static_cast<int>(count), max);

		for (int i = 0; i < taken; ++i)
		{
			out[i] = items[head];
			head = (head + 1) % Capacity;
		}

		count -= static_cast<size_t>(taken);
		return taken;
	}

	void Clear()
	{
		head = 0;
		count = 0;
	}
};

constexpr uintptr_t kRecoveryGlobals[] = {
	GameOffsets::kLiveRecoveryAir,
	GameOffsets::kLiveRecoveryDown,
	GameOffsets::kLiveRecoveryQuick,
};

constexpr size_t kRecoveryCount = sizeof(kRecoveryGlobals) / sizeof(kRecoveryGlobals[0]);

enum class Sub : uint8_t
{
	WaitReady,
	Delay,
	Feed,
};

struct Work
{
	bool active = false;
	Request request;
	Status status;

	int phaseTicks = 0;
	int calmTicks = 0;

	int center = 0;
	int defaultDistance = 0;
	int direction = 1;
	int distance = 0;
	bool corner = false;
	bool selfCorner = false;
	bool probing = false;
	int probeX = 0;
	int probeLimit = 0;
	int clampedTicks = 0;
	int homeTarget = 0;
	int dummyTarget = 0;
	int holdTicks = 0;

	size_t stepIndex = 0;
	Sub sub = Sub::WaitReady;
	int subTicks = 0;
	int waitTicks = 0;
	size_t feedIndex = 0;
	uint8_t held = 0;
	int holdLeft[4] = { -1, -1, -1, -1 };
	bool mirror = false;

	int lastMoveStep = -1;
	uint32_t commandAtFeed = 0;
	uint32_t moveTimeAtFeed = 0;
	int hitsAtLastMoveFeed = 0;
	bool lastMoveHit = false;
	bool lastMoveOut = true;

	bool comboWasActive = false;
	int lastHits = 0;
	int finishTicks = 0;

	size_t tapeIndex = 0;

	bool recoverySaved = false;
	uint32_t savedRecovery[kRecoveryCount] = {};
};

struct SideEvents
{
	RingBuffer<ComboRunner::MoveEvent, kEventCapacity> queue;
	uint32_t lastCommand = 0;
	uint32_t lastMoveTime = 0;
	int hitsAtMove = 0;
	bool out = true;
	int freeTick = -1;
	RingBuffer<ComboRunner::InputEvent, kInputCapacity> inputs;
	int lastInput = -1;
	int changeTick = -1;
};

std::mutex g_mutex;
std::atomic<bool> g_hasCommand{ false };
std::atomic<bool> g_busy{ false };
bool g_hasPending = false;
Request g_pending;
bool g_stopRequested = false;
Status g_shared;
SideEvents g_events[kPlayers];

Work g_work;
std::atomic<int> g_tick{ 0 };
bool g_dirtyStatus = false;
bool g_samplingActive = false;

// Button byte layout depends on the player's key config, so calibrate once per home side.
int g_calibratedSide = -1;
constexpr int kCalibrateGiveUpTicks = 600;

int CurrentTick()
{
	return g_tick.load(std::memory_order_relaxed);
}

void* CharaOf(int side)
{
	return side >= 0 && side < kPlayers ? MemoryMap::GetCharaSlot(side) : nullptr;
}

bool ReadState(int side, PlayerState::State& out)
{
	void* const chara = CharaOf(side);
	return chara != nullptr && PlayerState::Read(chara, out);
}

bool ReadX(int side, int& out)
{
	void* const chara = CharaOf(side);
	uint32_t value = 0;

	if (chara == nullptr || !MemoryMap::ReadStructDword(chara, GameOffsets::kPlayerDataBaseX, value))
		return false;

	out = static_cast<int>(value);
	return true;
}

void WriteX(int side, int x)
{
	uint8_t* const chara = static_cast<uint8_t*>(CharaOf(side));

	if (chara != nullptr)
		TryWriteDword(chara + GameOffsets::kPlayerDataBaseX, static_cast<uint32_t>(x));
}

void ApplyGrd()
{
	const int home = PlayerControl::GetHomeSide();
	const int dummy = home == 0 ? 1 : 0;

	if (g_work.request.homeGrd >= 0)
		GrdWatch::WriteGrd(home, g_work.request.homeGrd);

	if (g_work.request.dummyGrd >= 0)
		GrdWatch::WriteGrd(dummy, g_work.request.dummyGrd);
}

ComboRunner::ComboInfo ReadComboNow()
{
	ComboRunner::ComboInfo info = { false, 0, 0 };

	for (int player = 0; player < kPlayers; ++player)
	{
		ComboProration::Reading reading = {};

		if (!ComboProration::Read(player, reading) || !reading.active)
			continue;

		info.active = true;
		info.hits = (std::max)(info.hits, reading.hits);
		info.damage = (std::max)(info.damage, reading.damage);
	}

	return info;
}

uint8_t MirrorLever(uint8_t lever)
{
	switch (lever)
	{
	case 1: return 3;
	case 3: return 1;
	case 4: return 6;
	case 6: return 4;
	case 7: return 9;
	case 9: return 7;
	default: return lever;
	}
}

bool Ready(const PlayerState::State& state, bool hitSinceFeed)
{
	if (state.actionable || state.cancelFree)
		return true;

	if (state.cancelNormal == GameOffsets::kCancelAlways || state.cancelSpecial == GameOffsets::kCancelAlways)
		return true;

	if (!hitSinceFeed)
		return false;

	const auto onHit = [](uint8_t flag) {
		return flag == GameOffsets::kCancelOnHit || flag == GameOffsets::kCancelOnSuccessfulHit;
	};

	return onHit(state.cancelNormal) || onHit(state.cancelSpecial);
}

bool AttackOut(const PlayerState::State& state, bool hitSinceFeed)
{
	return state.attackBoxes > 0 || state.projectileActive || hitSinceFeed;
}

// Moves without active frames in the frame data (dash, jump) are out once the side is free again.
bool NoAttackMoveDone(int side, const PlayerState::State& state, bool hitSinceFeed)
{
	int chara = -1;
	int pattern = 0;

	if (!FrameMeter::GetCharaAndPattern(side, chara, pattern))
		return false;

	FrameDataTable::Pattern authored = {};

	if (!FrameDataTable::Get(chara, state.pattern, authored) || authored.active > 0)
		return false;

	return state.actionable || Ready(state, hitSinceFeed);
}

void SetPhase(Phase phase)
{
	g_work.status.phase = phase;
	g_work.phaseTicks = 0;
}

void SaveRecovery()
{
	if (g_work.recoverySaved)
		return;

	for (size_t index = 0; index < kRecoveryCount; ++index)
		TryReadDword(reinterpret_cast<const void*>(RvaToAddress(kRecoveryGlobals[index])), g_work.savedRecovery[index]);

	g_work.recoverySaved = true;

	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryAir)), kRecoveryAll);
	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryDown)), kRecoveryAll);
	TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kLiveRecoveryQuick)), kQuickRecoveryOn);
}

void RestoreRecovery()
{
	if (!g_work.recoverySaved)
		return;

	for (size_t index = 0; index < kRecoveryCount; ++index)
		TryWriteDword(reinterpret_cast<void*>(RvaToAddress(kRecoveryGlobals[index])), g_work.savedRecovery[index]);

	g_work.recoverySaved = false;
}

void Finish(bool verified, const char* reason)
{
	RestoreRecovery();
	PlayerControl::StopScript(PlayerControl::GetHomeSide());

	g_work.status.played = g_work.request.play && (!g_work.request.steps.empty() || !g_work.request.tape.empty());
	g_work.status.verified = verified;
	g_work.status.dropped = g_work.status.played && !verified;
	g_work.status.reason = reason != nullptr ? reason : "";
	g_work.active = false;
	g_dirtyStatus = true;
	SetPhase(Phase::Done);

	LOG("combo runner: done, %s (%s), %d hit(s)", verified ? "verified" : "not verified",
		g_work.status.reason.c_str(), g_work.status.maxHits);
}

void Drop(const char* code, int step)
{
	g_work.status.reasonStep = step;
	Finish(false, code);
}

void BeginRunning()
{
	ApplyGrd();
	if (!g_work.request.play || (g_work.request.steps.empty() && g_work.request.tape.empty()))
	{
		Finish(false, "");
		return;
	}

	if (g_work.request.recovery)
		SaveRecovery();

	g_work.stepIndex = 0;
	g_work.sub = Sub::WaitReady;
	g_work.subTicks = 0;
	g_work.waitTicks = 0;
	g_work.feedIndex = 0;
	g_work.held = 0;
	g_work.lastMoveStep = -1;
	g_work.lastMoveHit = false;
	g_work.comboWasActive = false;
	g_work.lastHits = 0;
	g_work.finishTicks = 0;
	g_work.tapeIndex = 0;
	SetPhase(Phase::Running);
}

void BeginSettling()
{
	SetPhase(Phase::Settling);
}

void BeginPlacing()
{
	const int home = PlayerControl::GetHomeSide();
	const int dummy = home == 0 ? 1 : 0;
	int homeX = 0;
	int dummyX = 0;

	if (g_work.request.exact)
	{
		g_work.probing = false;
		g_work.corner = false;
		g_work.selfCorner = false;
		g_work.holdTicks = 0;
		g_work.clampedTicks = 0;
		g_work.homeTarget = g_work.request.homeX;
		g_work.dummyTarget = g_work.request.dummyX;
		LOG("combo runner: exact start, home x %d, dummy x %d, grd %d / %d", g_work.request.homeX,
			g_work.request.dummyX, g_work.request.homeGrd, g_work.request.dummyGrd);
		SetPhase(Phase::Placing);
		return;
	}

	const Position position = g_work.request.position;

	if (position == Position::None || !ReadX(home, homeX) || !ReadX(dummy, dummyX))
	{
		BeginSettling();
		return;
	}

	g_work.center = (homeX + dummyX) / 2;
	g_work.defaultDistance = (std::max)(std::abs(dummyX - homeX), 1);
	g_work.selfCorner = position == Position::CornerBack;
	g_work.corner = position != Position::Center;
	// Toward the wall: the dummy's side, or home's own side with its back to the corner.
	g_work.direction = g_work.request.homeOnLeft != g_work.selfCorner ? 1 : -1;
	g_work.distance = g_work.request.distance > 0 ? g_work.request.distance
		: g_work.defaultDistance * kCloseDistancePercent / 100;

	g_work.holdTicks = 0;
	g_work.clampedTicks = 0;

	if (g_work.corner)
	{
		g_work.probing = true;
		g_work.probeX = g_work.center + g_work.direction * g_work.distance / 2;
		g_work.probeLimit = g_work.center + g_work.direction * g_work.defaultDistance * kCornerProbeSpanPercent / 100;
	}
	else
	{
		g_work.probing = false;
		g_work.dummyTarget = g_work.center + g_work.direction * g_work.distance / 2;
		g_work.homeTarget = g_work.center - g_work.direction * g_work.distance / 2;
	}

	SetPhase(Phase::Placing);
}

void TickCalibrating()
{
	if (g_work.phaseTicks == 0)
		PlayerControl::Calibrate();

	++g_work.phaseTicks;

	if (g_work.phaseTicks < 3 || (PlayerControl::IsCalibrating() && g_work.phaseTicks < kCalibrateGiveUpTicks))
		return;

	if (!PlayerControl::IsCalibrating() && PlayerControl::IsCalibrated())
	{
		g_calibratedSide = PlayerControl::GetHomeSide();
		LOG("combo runner: buttons calibrated for side %d (%s)", g_calibratedSide, PlayerControl::GetStatus());
	}
	else
	{
		LOG("combo runner: calibration incomplete (%s)", PlayerControl::GetStatus());
	}

	SetPhase(Phase::Resetting);
}

void TickResetting()
{
	if (!g_work.request.reset)
	{
		BeginPlacing();
		return;
	}

	if (g_work.phaseTicks == 0)
	{
		uint32_t scene = 0;

		if (TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneId)), scene) &&
			scene == GameOffsets::kSceneBattle)
		{
			TryWriteDword(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kSceneRequest)), 1);
		}
	}

	++g_work.phaseTicks;

	if (g_work.phaseTicks < kResetSettleTicks)
		return;

	PlayerState::State a = {};
	PlayerState::State b = {};
	const bool calm = ReadState(0, a) && ReadState(1, b) && a.actionable && b.actionable &&
		a.hitstop == 0 && b.hitstop == 0;

	g_work.calmTicks = calm ? g_work.calmTicks + 1 : 0;

	if (g_work.calmTicks >= kResetCalmTicks || g_work.phaseTicks >= kResetGiveUpTicks)
		BeginPlacing();
}

void TickPlacingBefore()
{
	const int home = PlayerControl::GetHomeSide();
	const int dummy = home == 0 ? 1 : 0;

	if (g_work.probing)
	{
		const int step = (std::max)(g_work.defaultDistance / 3, 1);
		g_work.probeX += g_work.direction * step;

		if ((g_work.direction > 0 && g_work.probeX > g_work.probeLimit) ||
			(g_work.direction < 0 && g_work.probeX < g_work.probeLimit))
		{
			g_work.probeX = g_work.probeLimit;
		}

		const int walled = g_work.selfCorner ? home : dummy;
		WriteX(walled, g_work.probeX);
		WriteX(walled == home ? dummy : home, g_work.probeX - g_work.direction * g_work.distance);
		++g_work.phaseTicks;
		return;
	}

	WriteX(dummy, g_work.dummyTarget);
	WriteX(home, g_work.homeTarget);
	ApplyGrd();
	++g_work.holdTicks;
}

void LockCorner(int wall)
{
	g_work.probing = false;
	int& walledTarget = g_work.selfCorner ? g_work.homeTarget : g_work.dummyTarget;
	int& otherTarget = g_work.selfCorner ? g_work.dummyTarget : g_work.homeTarget;
	walledTarget = wall;
	otherTarget = wall - g_work.direction * g_work.distance;
	g_work.holdTicks = 0;
}

void TickPlacingAfter()
{
	const int home = PlayerControl::GetHomeSide();
	const int dummy = home == 0 ? 1 : 0;

	if (g_work.probing)
	{
		int x = 0;

		if (!ReadX(g_work.selfCorner ? home : dummy, x))
			return;

		const bool clamped = g_work.direction * (x - g_work.probeX) < 0;

		if (clamped)
		{
			g_work.probeX = x;
			++g_work.clampedTicks;
		}

		if (g_work.clampedTicks >= kProbeClampTicks)
		{
			LockCorner(x);
			return;
		}

		if (g_work.phaseTicks >= kProbeMaxTicks || g_work.probeX == g_work.probeLimit)
		{
			LOG("combo runner: the stage edge did not stop the dummy, using %d", g_work.probeX);
			LockCorner(g_work.probeX);
		}

		return;
	}

	if (g_work.holdTicks >= kPlaceHoldTicks)
		BeginSettling();
}

void TickSettling()
{
	++g_work.phaseTicks;

	if (g_work.phaseTicks >= kSettleTicks)
		BeginRunning();
}

void FinishStep(bool expectMove, int hits)
{
	ComboRunner::StepResult& result = g_work.status.steps[g_work.stepIndex];

	if (expectMove)
	{
		g_work.lastMoveStep = static_cast<int>(g_work.stepIndex);
		g_work.hitsAtLastMoveFeed = hits;
		g_work.lastMoveHit = false;
		g_work.lastMoveOut = false;
	}
	else
	{
		result.started = true;
	}

	++g_work.stepIndex;
	g_work.sub = Sub::WaitReady;
	g_work.waitTicks = 0;
	g_work.feedIndex = 0;
}

void MarkFed(int home)
{
	ComboRunner::StepResult& result = g_work.status.steps[g_work.stepIndex];
	result.fed = true;
	result.fedTick = CurrentTick();

	PlayerState::State state = {};

	if (ReadState(home, state))
	{
		g_work.commandAtFeed = state.command;
		g_work.moveTimeAtFeed = state.mvCountFrame;
	}

	g_work.mirror = Camera::GetFacing(CharaOf(home)) < 0;
}

void SetHoldTimers(uint8_t mask, int value)
{
	for (int bit = 0; bit < 4; ++bit)
	{
		if ((mask & (1u << bit)) != 0)
			g_work.holdLeft[bit] = value;
	}
}

void TickHoldTimers()
{
	for (int bit = 0; bit < 4; ++bit)
	{
		int& left = g_work.holdLeft[bit];

		if (left < 0)
			continue;

		if (left == 0)
		{
			g_work.held = static_cast<uint8_t>(g_work.held & ~(1u << bit));
			left = -1;
			continue;
		}

		--left;
	}
}

void TickTape()
{
	const int home = PlayerControl::GetHomeSide();
	const std::vector<Frame>& tape = g_work.request.tape;
	const Frame frame = g_work.tapeIndex < tape.size() ? tape[g_work.tapeIndex] : Frame{ 0, 0 };

	g_work.status.step = static_cast<int>(g_work.tapeIndex);
	++g_work.tapeIndex;

	if (g_work.tapeIndex >= tape.size())
		SetPhase(Phase::Finishing);

	const PlayerControl::Input input = { frame.lever, frame.buttons };
	PlayerControl::RunScript(home, &input, 1);
	PlayerControl::KeepAlive();
}

void TickRunning()
{
	if (!g_work.request.tape.empty())
	{
		TickTape();
		return;
	}

	TickHoldTimers();

	const int home = PlayerControl::GetHomeSide();
	const ComboRunner::ComboInfo combo = ReadComboNow();
	const int hits = combo.active ? combo.hits : 0;

	PlayerState::State state = {};
	const bool haveState = ReadState(home, state);

	Frame out = { 0, g_work.held };
	bool emitted = false;

	for (int guard = 0; guard < 16 && !emitted && g_work.stepIndex < g_work.request.steps.size(); ++guard)
	{
		const Step& step = g_work.request.steps[g_work.stepIndex];
		g_work.status.step = static_cast<int>(g_work.stepIndex);

		if (g_work.sub == Sub::WaitReady)
		{
			++g_work.waitTicks;

			if (g_work.lastMoveStep >= 0 && !g_work.status.steps[g_work.lastMoveStep].started)
			{
				if (g_work.waitTicks > kStartTimeoutTicks)
				{
					Drop("not_started", g_work.lastMoveStep);
					return;
				}

				emitted = true;
				break;
			}

			const bool hitSinceFeed = hits > g_work.hitsAtLastMoveFeed;

			// A learned gap puts the step lead frames before the free frame (the Training replays the same ticks).
			const int prevStart = g_work.lastMoveStep >= 0 ? g_work.status.steps[g_work.lastMoveStep].startTick : -1;
			const bool early = step.lead > 0 && step.gap > 0 && prevStart >= 0;

			if (early)
			{
				if (CurrentTick() - prevStart < step.gap - step.lead)
				{
					if (g_work.waitTicks > kReadyTimeoutTicks)
					{
						Drop("not_free", static_cast<int>(g_work.stepIndex));
						return;
					}

					emitted = true;
					break;
				}

				g_work.lastMoveOut = true;
			}

			// A cancel flag during startup must not let the next move in before the previous one is out.
			if (g_work.lastMoveStep >= 0 && !g_work.lastMoveOut)
			{
				if (haveState && (AttackOut(state, hitSinceFeed) || NoAttackMoveDone(home, state, hitSinceFeed)))
					g_work.lastMoveOut = true;
				else if (haveState && g_work.waitTicks > kOutGiveUpTicks && Ready(state, hitSinceFeed))
					g_work.lastMoveOut = true;
			}

			if (!early && (!haveState || !g_work.lastMoveOut || !Ready(state, hitSinceFeed)))
			{
				if (g_work.waitTicks > kReadyTimeoutTicks)
				{
					Drop("not_free", static_cast<int>(g_work.stepIndex));
					return;
				}

				emitted = true;
				break;
			}

			if (!early && prevStart >= 0)
				g_work.status.steps[g_work.stepIndex].gap = CurrentTick() - prevStart;

			g_work.sub = Sub::Delay;
			g_work.subTicks = (std::max)(step.delay, 0);
		}

		if (g_work.sub == Sub::Delay)
		{
			if (g_work.subTicks > 0)
			{
				--g_work.subTicks;
				emitted = true;
				break;
			}

			g_work.sub = Sub::Feed;
			g_work.feedIndex = 0;
			MarkFed(home);
		}

		if (step.kind == StepKind::Hold)
		{
			g_work.held = static_cast<uint8_t>(g_work.held | step.mask);
			out.buttons = static_cast<uint8_t>(out.buttons | step.mask);
			SetHoldTimers(step.mask, -1);
			FinishStep(false, hits);
			continue;
		}

		if (step.kind == StepKind::Idle)
		{
			FinishStep(false, hits);
			continue;
		}

		if (step.kind == StepKind::Release)
		{
			g_work.held = static_cast<uint8_t>(g_work.held & ~step.mask);
			SetHoldTimers(step.mask, -1);
		}

		const Frame frame = step.frames.empty() ? Frame{ 0, 0 } : step.frames[g_work.feedIndex];
		out.lever = g_work.mirror ? MirrorLever(frame.lever) : frame.lever;
		out.buttons = static_cast<uint8_t>(frame.buttons | g_work.held);
		emitted = true;
		++g_work.feedIndex;

		if (g_work.feedIndex >= step.frames.size())
		{
			if (step.holdMask != 0)
			{
				g_work.held = static_cast<uint8_t>(g_work.held | step.holdMask);
				SetHoldTimers(step.holdMask, step.holdFrames > 0 ? step.holdFrames - 1 : -1);
			}

			FinishStep(step.expectMove, hits);
		}
	}

	if (g_work.stepIndex >= g_work.request.steps.size() && g_work.sub == Sub::WaitReady)
		SetPhase(Phase::Finishing);

	const PlayerControl::Input input = { out.lever, out.buttons };
	PlayerControl::RunScript(home, &input, 1);
	PlayerControl::KeepAlive();
}

void TickFinishingBefore()
{
	TickHoldTimers();
	const int home = PlayerControl::GetHomeSide();
	const PlayerControl::Input input = { 0, g_work.held };
	PlayerControl::RunScript(home, &input, 1);
	PlayerControl::KeepAlive();
	++g_work.finishTicks;
}

void TrackMoveStart()
{
	if (g_work.lastMoveStep < 0)
		return;

	ComboRunner::StepResult& result = g_work.status.steps[g_work.lastMoveStep];

	if (result.started)
		return;

	PlayerState::State state = {};

	if (!ReadState(PlayerControl::GetHomeSide(), state))
		return;

	const bool restarted = state.mvCountFrame < g_work.moveTimeAtFeed && state.command != 0;

	if (state.command != g_work.commandAtFeed || restarted)
	{
		result.started = true;
		result.command = state.command;
		const int now = CurrentTick();
		const int change = g_events[PlayerControl::GetHomeSide()].changeTick;
		result.startTick = change >= result.fedTick && change <= now ? change : now;
	}
}

// Active frames that last a single tick fall between two BeforeTick reads.
void TrackMoveOut()
{
	if (g_work.lastMoveStep < 0 || g_work.lastMoveOut || !g_work.status.steps[g_work.lastMoveStep].started)
		return;

	PlayerState::State state = {};

	if (!ReadState(PlayerControl::GetHomeSide(), state))
		return;

	const ComboRunner::ComboInfo combo = ReadComboNow();
	const bool hitSinceFeed = combo.active && combo.hits > g_work.hitsAtLastMoveFeed;

	if (AttackOut(state, hitSinceFeed))
		g_work.lastMoveOut = true;
}

void Conclude()
{
	if (!g_work.request.tape.empty())
	{
		if (g_work.status.maxHits >= (std::max)(g_work.request.expectHits, 1))
			Finish(true, "verified");
		else
			Drop("combo_broke", static_cast<int>(g_work.tapeIndex));
	}
	else if (g_work.lastMoveHit)
		Finish(true, "verified");
	else
		Drop("last_missed", g_work.lastMoveStep);
}

void TrackCombo()
{
	const ComboRunner::ComboInfo combo = ReadComboNow();
	Status& status = g_work.status;

	status.hits = combo.active ? combo.hits : 0;

	if (combo.active)
	{
		status.maxHits = (std::max)(status.maxHits, combo.hits);
		status.damage = (std::max)(status.damage, combo.damage);

		if (g_work.lastMoveStep >= 0 && combo.hits > g_work.hitsAtLastMoveFeed)
			g_work.lastMoveHit = true;
	}

	const bool restarted = combo.active && g_work.comboWasActive && combo.hits < g_work.lastHits;
	const bool ended = (!combo.active && g_work.comboWasActive) || restarted;

	g_work.comboWasActive = combo.active;
	g_work.lastHits = combo.active ? combo.hits : 0;

	if (ended)
	{
		if (status.phase == Phase::Running && g_work.request.tape.empty())
			Drop("combo_broke", static_cast<int>(g_work.stepIndex));
		else
			Conclude();

		return;
	}

	if (status.phase != Phase::Finishing)
		return;

	if (status.maxHits == 0 && g_work.finishTicks >= kNoHitGiveUpTicks)
	{
		Finish(false, "no_hit");
		return;
	}

	if (g_work.finishTicks >= kFinishGiveUpTicks)
		Conclude();
}

void ResetEvents()
{
	std::lock_guard<std::mutex> lock(g_mutex);

	for (SideEvents& events : g_events)
	{
		events.queue.Clear();
		events.inputs.Clear();
		events.lastCommand = 0;
		events.lastMoveTime = 0;
		events.hitsAtMove = 0;
		events.out = true;
		events.freeTick = -1;
		events.lastInput = -1;
		events.changeTick = -1;
	}
}

void SampleInput(int side, SideEvents& events, int tick)
{
	PlayerControl::Input input = {};

	if (!PlayerControl::ReadInput(side, input))
		return;

	void* const chara = CharaOf(side);
	const uint8_t lever = chara != nullptr && Camera::GetFacing(chara) < 0 ? MirrorLever(input.lever) : input.lever;
	// Screen directions: the facing flips in the middle of motions on cross-ups, the tape must not.
	const uint8_t pad = PlayerControl::PadLever(side);
	const int packed = (pad << 16) | (lever << 8) | input.buttons;

	if (packed == events.lastInput)
		return;

	events.lastInput = packed;

	std::lock_guard<std::mutex> lock(g_mutex);
	events.inputs.Push({ tick, lever, input.buttons, pad });
}

void SampleEvents()
{
	if (ComboRunner::BlockedReason() != nullptr)
	{
		if (g_samplingActive)
		{
			ResetEvents();
			g_samplingActive = false;
		}

		return;
	}

	g_samplingActive = true;
	const int tick = g_tick.load(std::memory_order_relaxed);
	const ComboRunner::ComboInfo combo = ReadComboNow();

	for (int side = 0; side < kPlayers; ++side)
	{
		PlayerState::State state = {};

		if (!ReadState(side, state))
			continue;

		SideEvents& events = g_events[side];

		SampleInput(side, events, tick);
		const bool restarted = state.mvCountFrame < events.lastMoveTime && state.command == events.lastCommand;
		const bool changed = state.command != events.lastCommand;

		events.lastCommand = state.command;
		events.lastMoveTime = state.mvCountFrame;

		const int hits = combo.active ? combo.hits : 0;
		const bool hitSinceMove = hits > events.hitsAtMove;

		if (!events.out && (AttackOut(state, hitSinceMove) || state.actionable))
			events.out = true;

		if (events.out && events.freeTick < 0 && Ready(state, hitSinceMove))
			events.freeTick = tick;

		if (state.command == 0 || (!changed && !restarted))
			continue;

		events.changeTick = tick;

		std::lock_guard<std::mutex> lock(g_mutex);
		events.queue.Push({ state.command, tick, hits, events.freeTick, PlayerState::IsAirborne(state) });
		events.hitsAtMove = hits;
		events.out = false;
		events.freeTick = -1;
	}
}

void Publish()
{
	int x = 0;
	const int home = PlayerControl::GetHomeSide();

	if (ReadX(home, x))
		g_work.status.homeX = x;

	if (ReadX(home == 0 ? 1 : 0, x))
		g_work.status.dummyX = x;

	g_work.status.tick = g_tick.load(std::memory_order_relaxed);
	g_dirtyStatus = false;

	std::lock_guard<std::mutex> lock(g_mutex);
	g_shared = g_work.status;
	g_busy.store(g_hasPending || g_work.active, std::memory_order_release);
}

void Abort(const char* reason)
{
	RestoreRecovery();
	PlayerControl::StopScript(PlayerControl::GetHomeSide());
	g_work.active = false;
	g_work.status.reason = reason;
	g_work.status.played = false;
	g_work.status.verified = false;
	g_work.status.dropped = false;
	g_dirtyStatus = true;
	SetPhase(Phase::Idle);
	LOG("combo runner: stopped, %s", reason);
}

}

const char* ComboRunner::BlockedReason()
{
	if (!IsMeasuredGameBuild())
		return "unsupported_build";

	if (OnlineState::IsOnline())
		return "online";

	if (ReplayState::IsPlaying())
		return "replay";

	if (!GameState::IsTrainingBattle() || !GameState::AllowsTrainingTools())
		return "not_training";

	return nullptr;
}

bool ComboRunner::Start(const Request& request, std::string& outError)
{
	const char* const blocked = BlockedReason();

	if (blocked != nullptr)
	{
		outError = blocked;
		return false;
	}

	if (FrameStepper::IsPaused())
		FrameStepper::SetPaused(false);

	std::lock_guard<std::mutex> lock(g_mutex);
	g_pending = request;
	g_hasPending = true;
	g_stopRequested = false;
	g_hasCommand.store(true, std::memory_order_release);
	g_busy.store(true, std::memory_order_release);
	return true;
}

void ComboRunner::Stop()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_hasPending = false;
	g_stopRequested = true;
	g_hasCommand.store(true, std::memory_order_release);

	if (g_shared.phase == Phase::Idle || g_shared.phase == Phase::Done)
		g_busy.store(false, std::memory_order_release);
}

bool ComboRunner::IsBusy()
{
	return g_busy.load(std::memory_order_acquire);
}

ComboRunner::Status ComboRunner::Snapshot()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	Status out = g_shared;
	out.tick = g_tick.load(std::memory_order_relaxed);
	return out;
}

int ComboRunner::Drain(int side, MoveEvent* out, int max)
{
	if (side < 0 || side >= kPlayers || out == nullptr || max <= 0)
		return 0;

	std::lock_guard<std::mutex> lock(g_mutex);
	return g_events[side].queue.Drain(out, max);
}

bool ComboRunner::ReadPlayer(int side, PlayerInfo& out)
{
	out = PlayerInfo();
	void* const chara = CharaOf(side);
	PlayerState::State state = {};

	if (chara == nullptr || !PlayerState::Read(chara, state) || !Camera::GetWorldPosition(chara, out.x, out.y))
		return false;

	out.facing = Camera::GetFacing(chara);
	out.command = state.command;
	out.pattern = state.pattern;
	out.baseX = 0;
	ReadX(side, out.baseX);
	int grdSide = 0;
	out.grd = -1;
	if (!GrdWatch::ReadGrd(side, grdSide, out.grd))
		out.grd = -1;
	return true;
}

ComboRunner::ComboInfo ComboRunner::ReadCombo()
{
	return ReadComboNow();
}

void ComboRunner::BeforeTick()
{
	g_tick.fetch_add(1, std::memory_order_relaxed);

	bool stop = false;
	bool start = false;
	Request request;

	if (g_hasCommand.load(std::memory_order_acquire))
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_hasCommand.store(false, std::memory_order_relaxed);
		stop = g_stopRequested;
		g_stopRequested = false;

		if (g_hasPending)
		{
			request = std::move(g_pending);
			g_hasPending = false;
			start = true;
		}
	}

	if (stop && g_work.active)
	{
		Abort("stopped");
		Publish();
	}

	if (start)
	{
		if (g_work.active)
			Abort("replaced");

		g_work = Work();
		g_work.active = true;
		g_work.request = std::move(request);
		g_work.status.steps.resize(g_work.request.steps.size());
		const bool drives = g_work.request.play && (!g_work.request.steps.empty() || !g_work.request.tape.empty());
		SetPhase(drives && g_calibratedSide != PlayerControl::GetHomeSide() ? Phase::Calibrating : Phase::Resetting);
		LOG("combo runner: start, %d step(s), tape %d frame(s)", static_cast<int>(g_work.request.steps.size()),
			static_cast<int>(g_work.request.tape.size()));
	}

	if (!g_work.active)
		return;

	if (BlockedReason() != nullptr)
	{
		g_calibratedSide = -1;
		Abort("left_training");
		Publish();
		return;
	}

	switch (g_work.status.phase)
	{
	case Phase::Calibrating:
		TickCalibrating();
		break;
	case Phase::Resetting:
		TickResetting();
		break;
	case Phase::Placing:
		TickPlacingBefore();
		break;
	case Phase::Settling:
		TickSettling();
		break;
	case Phase::Running:
		TickRunning();
		break;
	case Phase::Finishing:
		TickFinishingBefore();
		break;
	default:
		break;
	}
}

void ComboRunner::AfterTick()
{
	SampleEvents();

	if (!g_work.active)
	{
		if (g_dirtyStatus)
			Publish();

		return;
	}

	switch (g_work.status.phase)
	{
	case Phase::Placing:
		TickPlacingAfter();
		break;
	case Phase::Running:
		TrackMoveStart();
		TrackMoveOut();
		TrackCombo();
		break;
	case Phase::Finishing:
		TrackMoveStart();
		TrackCombo();
		break;
	default:
		break;
	}

	Publish();
}

int ComboRunner::DrainInputs(int side, InputEvent* out, int max)
{
	if (side < 0 || side >= kPlayers || out == nullptr || max <= 0)
		return 0;

	std::lock_guard<std::mutex> lock(g_mutex);
	return g_events[side].inputs.Drain(out, max);
}
