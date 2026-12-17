#include "Training/Meter/ReloadMeter.h"

#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/PlayerState.h"

#include <mutex>

namespace {

constexpr uint16_t kPatternReload = 175;
constexpr int kPpReloadTime = 2;
constexpr int kPpReloadState = 3;
constexpr int kStateSuccess = 10;
constexpr int kStateFail = 100;

struct Tracker
{
	int charaId = -1;
	bool inReload = false;
	bool recorded = false;
	int prevTime = 0;
	int prevState = 0;
	uint32_t prevMvCount = 0;
	int attempts = 0;
	int hits = 0;
	int pressedAttempts = 0;
	int sumHitFrame = 0;
	int sumPressedFrame = 0;
	int streak = 0;
	int bestStreak = 0;
	ReloadMeter::Attempt last = {};
};

std::mutex g_mutex;
Tracker g_trackers[ReloadMeter::kPlayers] = {};
bool g_wasInMatch = false;

int RecoveryDelta(int frame)
{
	if (frame == 18)
		return -2;
	if (frame <= 20)
		return -1;
	if (frame == 21)
		return 0;
	if (frame <= 23)
		return 1;
	return 2;
}

void ClearAttempt(Tracker& tracker)
{
	tracker.inReload = false;
	tracker.recorded = false;
	tracker.prevTime = 0;
	tracker.prevState = 0;
	tracker.prevMvCount = 0;
}

void ClearAll()
{
	for (Tracker& tracker : g_trackers)
		tracker = {};
}

void RecordResult(Tracker& tracker, ReloadMeter::Outcome outcome, int frame)
{
	tracker.recorded = true;
	++tracker.attempts;
	tracker.last = {};
	tracker.last.outcome = outcome;
	tracker.last.frame = frame;

	if (outcome == ReloadMeter::Outcome::Hit)
	{
		tracker.last.windowDelta = frame - ReloadMeter::kWindowCenter;
		tracker.last.recoveryDelta = RecoveryDelta(frame);
		++tracker.hits;
		++tracker.pressedAttempts;
		tracker.sumHitFrame += frame;
		tracker.sumPressedFrame += frame;
		++tracker.streak;
		if (tracker.streak > tracker.bestStreak)
			tracker.bestStreak = tracker.streak;
		return;
	}

	tracker.streak = 0;

	if (outcome == ReloadMeter::Outcome::Early)
	{
		tracker.last.windowDelta = frame - ReloadMeter::kWindowStart;
		++tracker.pressedAttempts;
		tracker.sumPressedFrame += frame;
		return;
	}

	if (outcome == ReloadMeter::Outcome::Late)
	{
		tracker.last.windowDelta = frame - ReloadMeter::kWindowEnd;
		++tracker.pressedAttempts;
		tracker.sumPressedFrame += frame;
	}
}

void StepPlayer(int player)
{
	Tracker& tracker = g_trackers[player];
	void* const chara = MemoryMap::GetCharaSlot(player);
	if (chara == nullptr || !MemoryMap::IsSlotActive(chara))
	{
		ClearAttempt(tracker);
		return;
	}

	PlayerState::State state = {};
	if (!PlayerState::Read(chara, state))
	{
		ClearAttempt(tracker);
		return;
	}

	if (state.pattern != kPatternReload)
	{
		if (tracker.inReload && !tracker.recorded && tracker.prevTime >= ReloadMeter::kWindowEnd)
			RecordResult(tracker, ReloadMeter::Outcome::NoPress, 0);

		ClearAttempt(tracker);
		return;
	}

	int reloadTime = 0;
	int reloadState = 0;
	if (!MemoryMap::ReadParam(chara, kPpReloadTime, reloadTime) ||
		!MemoryMap::ReadParam(chara, kPpReloadState, reloadState))
	{
		return;
	}

	if (!tracker.inReload)
	{
		tracker.inReload = true;
		tracker.recorded = (reloadState == kStateSuccess || reloadState == kStateFail);
	}
	else if (state.mvCountFrame < tracker.prevMvCount || reloadState < tracker.prevState)
	{
		tracker.recorded = false;
	}

	if (!tracker.recorded)
	{
		if (reloadState == kStateSuccess)
		{
			RecordResult(tracker, ReloadMeter::Outcome::Hit, reloadTime);
		}
		else if (reloadState == kStateFail)
		{
			const ReloadMeter::Outcome outcome = reloadTime < ReloadMeter::kWindowStart
				? ReloadMeter::Outcome::Early
				: ReloadMeter::Outcome::Late;
			RecordResult(tracker, outcome, reloadTime);
		}
	}

	tracker.prevTime = reloadTime;
	tracker.prevState = reloadState;
	tracker.prevMvCount = state.mvCountFrame;
}

}

void ReloadMeter::SampleFromGameThread()
{
	const bool inTraining = !OnlineState::IsNetplay() && GameState::AllowsTrainingTools() &&
		GameState::IsTrainingBattle() && GameState::IsInMatch();
	if (!inTraining)
	{
		if (g_wasInMatch)
		{
			std::lock_guard<std::mutex> lock(g_mutex);
			ClearAll();
			g_wasInMatch = false;
		}
		return;
	}

	const int charas[kPlayers] = {
		GameState::GetLoadedCharacter(0),
		GameState::GetLoadedCharacter(1),
	};

	const bool anyEltnum = charas[0] == kCharaEltnum || charas[1] == kCharaEltnum;
	if (!anyEltnum && !g_wasInMatch)
		return;

	std::lock_guard<std::mutex> lock(g_mutex);
	g_wasInMatch = anyEltnum;

	for (int player = 0; player < kPlayers; ++player)
	{
		if (g_trackers[player].charaId != charas[player])
		{
			g_trackers[player] = {};
			g_trackers[player].charaId = charas[player];
		}

		if (charas[player] == kCharaEltnum)
			StepPlayer(player);
	}
}

bool ReloadMeter::GetSnapshot(int player, Snapshot& out)
{
	out = {};
	if (player < 0 || player >= kPlayers)
		return false;

	if (OnlineState::IsNetplay() || !GameState::AllowsTrainingTools() ||
		!GameState::IsTrainingBattle() || !GameState::IsInMatch())
	{
		return false;
	}

	if (GameState::GetLoadedCharacter(player) != kCharaEltnum)
		return false;

	std::lock_guard<std::mutex> lock(g_mutex);
	const Tracker& tracker = g_trackers[player];
	out.isEltnum = true;
	out.active = tracker.inReload;
	out.currentFrame = tracker.prevTime;
	out.attempts = tracker.attempts;
	out.hits = tracker.hits;
	out.pressedAttempts = tracker.pressedAttempts;
	out.sumHitFrame = tracker.sumHitFrame;
	out.sumPressedFrame = tracker.sumPressedFrame;
	out.streak = tracker.streak;
	out.bestStreak = tracker.bestStreak;
	out.last = tracker.last;
	return true;
}

void ReloadMeter::Reset()
{
	std::lock_guard<std::mutex> lock(g_mutex);
	for (Tracker& tracker : g_trackers)
	{
		const int charaId = tracker.charaId;
		tracker = {};
		tracker.charaId = charaId;
	}
}
