#pragma once

#include "Game/Rulesets/Ruleset.h"

#include <cstdint>

enum class EngineRule
{
	FrameExit,
	CommandReader,
	CommandOwnWindow,
	GuaranteedDamage,
	LeastDamage,
	MeterGain,
	RepeatedMoves,
	DamageScale,
	HitDecay,
	HitCounter,
	StageWidth,
	TurnOrder,
	CycleTie,
	SharedFrame,
	SameSpot,
	RetreatLoss,
	ScriptedPush,
	CounterStop,
	WallTouch,
	WallRecover,
	RecoverSide,
	FirstKnockout,
	StopDrift,
	JumpLength,
	Count
};

namespace EngineProfileTable
{
	// Goes up whenever a rule starts to give another result: two builds that disagree must not play each other.
	constexpr uint32_t kRevision = 6;
	constexpr int kRules = static_cast<int>(EngineRule::Count);
	constexpr int kRevisionShift = 24;
	static_assert(kRules <= kRevisionShift);
	constexpr int kFourFifthsSince = 110;

	template <typename... Rules>
	constexpr uint32_t Mask(Rules... rules)
	{
		return (0u | ... | (1u << static_cast<int>(rules)));
	}

	constexpr bool Has(uint32_t rules, EngineRule rule)
	{
		return (rules & Mask(rule)) != 0;
	}

	constexpr uint32_t kUni1 = Mask(EngineRule::FrameExit, EngineRule::CommandReader, EngineRule::GuaranteedDamage,
		EngineRule::LeastDamage, EngineRule::CycleTie, EngineRule::SharedFrame, EngineRule::FirstKnockout,
		EngineRule::HitCounter, EngineRule::StopDrift, EngineRule::JumpLength);
	constexpr uint32_t kBeforeClr = kUni1 | Mask(EngineRule::MeterGain, EngineRule::TurnOrder, EngineRule::SameSpot,
		EngineRule::WallTouch);
	constexpr uint32_t kClr = kUni1 | Mask(EngineRule::CommandOwnWindow, EngineRule::RetreatLoss);
	constexpr uint32_t kSt = kBeforeClr | Mask(EngineRule::RetreatLoss);
	constexpr uint32_t kUniel = kBeforeClr | Mask(EngineRule::RepeatedMoves, EngineRule::ScriptedPush, EngineRule::WallRecover);
	constexpr uint32_t kArcade = kUniel | Mask(EngineRule::DamageScale, EngineRule::HitDecay, EngineRule::StageWidth,
		EngineRule::CounterStop, EngineRule::RecoverSide);

	// Changes nothing in a fight between two players, so they may differ in it.
	constexpr uint32_t kOutsideOnline = Mask(EngineRule::HitCounter, EngineRule::JumpLength);

	constexpr uint32_t RulesOf(Ruleset ruleset, int version)
	{
		switch (ruleset)
		{
		case Ruleset::Clr:    return kClr;
		case Ruleset::St:     return kSt;
		case Ruleset::Uniel:  return kUniel;
		case Ruleset::Arcade: return kArcade;
		default:              break;
		}

		return version > 0 && version < kFourFifthsSince ? Mask(EngineRule::GuaranteedDamage) : 0;
	}

	constexpr uint32_t IdentityOf(uint32_t rules)
	{
		return (rules | kRevision << kRevisionShift) * 0x9e3779b1u;
	}

	constexpr uint32_t Fingerprint(Ruleset ruleset)
	{
		if (ruleset == Ruleset::Uni2)
			return 0;

		return IdentityOf(RulesOf(ruleset, 0) & ~kOutsideOnline);
	}
}
