#include "Training/Meter/LateDefence.h"

namespace {

constexpr int kNoFrame = -1;
constexpr uint8_t kTechButtons = LateDefence::kButtonA | LateDefence::kButtonD;
// Measured in training: A+D on the last waiting frame does not tech, one frame earlier does.
constexpr int kTechLeadFrames = 2;
constexpr uint16_t kPatternThrowWait = 56;
constexpr uint16_t kPatternThrowHit = 57;
constexpr uint16_t kPatternFirstReaction = 300;
constexpr uint8_t kLeverUpLeft = 7;
constexpr uint8_t kLeverColumns = 3;

const LateDefence::Notice kNothing = { LateDefence::Kind::None, 0 };

int Opponent(int side)
{
	return side == 0 ? 1 : 0;
}

bool HoldsBack(uint8_t lever, bool backIsLeft)
{
	return lever != 0 && lever % kLeverColumns == (backIsLeft ? 1 : 0);
}

uint8_t GroundGuard(uint8_t lever)
{
	if (lever >= kLeverUpLeft)
		return 0;

	return lever <= kLeverColumns ? LateDefence::kGuardCrouch : LateDefence::kGuardStand;
}

bool Blocks(uint8_t lever, const LateDefence::Frame& touched, int victim)
{
	const LateDefence::Fighter& self = touched.fighters[victim];
	const bool backIsLeft = self.x <= touched.fighters[Opponent(victim)].x;

	if (!HoldsBack(lever, backIsLeft))
		return false;

	const uint8_t guard = self.airborne ? LateDefence::kGuardAir : GroundGuard(lever);
	return (self.incomingGuard & guard) != 0;
}

bool FailedToBlock(const LateDefence::Fighter& before, const LateDefence::Fighter& after)
{
	return before.canBlock && before.incomingGuard != 0 && before.pattern < kPatternFirstReaction &&
		after.reacting && after.pattern >= kPatternFirstReaction;
}

bool ThrowLanded(const LateDefence::Fighter& before, const LateDefence::Fighter& after)
{
	return before.pattern == kPatternThrowWait && after.pattern == kPatternThrowHit;
}

}

bool LateDefence::AppliesTo(const Scene& scene)
{
	return !scene.online && (scene.training || scene.replay);
}

LateDefence::History::History()
	: m_frames{}
	, m_newest(kNoFrame)
{
	for (Frame& frame : m_frames)
		frame.id = kNoFrame;
}

void LateDefence::History::Push(const Frame& frame)
{
	if (frame.id < 0)
		return;

	m_frames[frame.id % kCapacity] = frame;
	m_newest = frame.id;
}

LateDefence::Notice LateDefence::History::Check(int victim) const
{
	if (victim < 0 || victim >= kFighters)
		return kNothing;

	const Notice tech = CheckTech(victim);
	return tech.kind != Kind::None ? tech : CheckBlock(victim);
}

const LateDefence::Frame* LateDefence::History::Find(int id) const
{
	if (id < 0)
		return nullptr;

	const Frame& frame = m_frames[id % kCapacity];
	return frame.id == id ? &frame : nullptr;
}

bool LateDefence::History::PressedTech(int id, int victim) const
{
	const Frame* const now = Find(id);
	const Frame* const before = Find(id - 1);

	if (now == nullptr || before == nullptr)
		return false;

	return (now->fighters[victim].buttons & kTechButtons) == kTechButtons &&
		(before->fighters[victim].buttons & kTechButtons) != kTechButtons;
}

LateDefence::Notice LateDefence::History::CheckTech(int victim) const
{
	const bool pressedNow = PressedTech(m_newest, victim);

	if (!pressedNow && !PressedTech(m_newest - 1, victim))
		return kNothing;

	const int attacker = Opponent(victim);

	for (int landed = m_newest; landed > m_newest - kLatestTech; --landed)
	{
		const Frame* const now = Find(landed);
		const Frame* const before = Find(landed - 1);

		if (now == nullptr || before == nullptr)
			return kNothing;

		if (!ThrowLanded(before->fighters[attacker], now->fighters[attacker]))
			continue;

		if (before->fighters[attacker].untechableThrow || now->fighters[attacker].untechableThrow)
			return kNothing;

		return JudgeTech(landed - kTechLeadFrames, victim);
	}

	return kNothing;
}

LateDefence::Notice LateDefence::History::JudgeTech(int lastInTime, int victim) const
{
	const int firstJudged = lastInTime + kTechLeadFrames;

	for (int id = lastInTime + 1; id <= m_newest; ++id)
	{
		if (!PressedTech(id, victim))
			continue;

		const int late = id - lastInTime;
		const bool isNews = id == m_newest || m_newest == firstJudged;

		return isNews && late <= kLatestTech ? Notice{ Kind::Tech, late } : kNothing;
	}

	return kNothing;
}

LateDefence::Notice LateDefence::History::CheckBlock(int victim) const
{
	for (int late = 1; late <= kLatestBlock; ++late)
	{
		const int id = m_newest - late + 1;
		const Frame* const now = Find(id);
		const Frame* const before = Find(id - 1);

		if (now == nullptr || before == nullptr)
			return kNothing;

		if (!FailedToBlock(before->fighters[victim], now->fighters[victim]))
			continue;

		if (!BlockedFirstAtNewest(id, victim))
			return kNothing;

		return { Kind::Block, late };
	}

	return kNothing;
}

bool LateDefence::History::BlockedFirstAtNewest(int hitId, int victim) const
{
	const Frame& touched = *Find(hitId - 1);

	for (int id = hitId - 1; id < m_newest; ++id)
	{
		if (Blocks(Find(id)->fighters[victim].lever, touched, victim))
			return false;
	}

	return Blocks(Find(m_newest)->fighters[victim].lever, touched, victim);
}
