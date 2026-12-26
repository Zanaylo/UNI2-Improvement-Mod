#pragma once

#include "Game/Battle/BalanceRules.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/PlayerState.h"
#include "Training/Meter/FrameMeter.h"

#include <cstdint>

namespace MovementKindDetail
{
	constexpr uint32_t kUni1AssaultGround = 0x18b;
	constexpr uint32_t kUni1DashForwardDouji = 0x192;
	constexpr uint32_t kUni1DashBackDouji = 0x193;

	constexpr uint16_t kJumpFirstPattern = 35;
	constexpr uint16_t kJumpLastPattern = 40;
	constexpr uint16_t kDashForwardPattern = 45;
	constexpr uint16_t kDashBackPattern = 46;

	inline FrameMeter::State ByCommand(uint32_t command)
	{
		switch (command)
		{
		case GameOffsets::kCommandDashForward:
		case GameOffsets::kCommandDashForwardDouji:
			return FrameMeter::State::Movement;
		case GameOffsets::kCommandDashBack:
		case GameOffsets::kCommandDashBackDouji:
			return FrameMeter::State::Backdash;
		case GameOffsets::kCommandAssaultAir:
		case GameOffsets::kCommandAssaultGround:
			return FrameMeter::State::AirMovement;
		default:
			break;
		}

		if (command >= GameOffsets::kCommandJumpFirst && command <= GameOffsets::kCommandJumpLast)
			return FrameMeter::State::Jump;

		return FrameMeter::State::None;
	}

	inline FrameMeter::State Uni1(uint32_t command)
	{
		switch (command)
		{
		case kUni1DashForwardDouji: return FrameMeter::State::Movement;
		case kUni1DashBackDouji:    return FrameMeter::State::Backdash;
		case kUni1AssaultGround:    return FrameMeter::State::AirMovement;
		default:                    return ByCommand(command);
		}
	}

	// The arcade gives 1100-1102 to both the jumps and 2C, 2B, 2A, and 400-401 to both the dashes and
	// the special follow-ups of chr000 and chr011: only the animation tells them apart.
	inline FrameMeter::State Arcade(uint32_t command, uint16_t pattern)
	{
		if (pattern >= kJumpFirstPattern && pattern <= kJumpLastPattern)
			return FrameMeter::State::Jump;

		if (pattern == kDashForwardPattern)
			return FrameMeter::State::Movement;

		if (pattern == kDashBackPattern)
			return FrameMeter::State::Backdash;

		const FrameMeter::State kind = Uni1(command);
		return kind == FrameMeter::State::AirMovement ? kind : FrameMeter::State::None;
	}
}

inline FrameMeter::State GetMovementKind(BalanceRules::Ruleset ruleset, uint32_t command,
	uint16_t pattern)
{
	switch (ruleset)
	{
	case BalanceRules::Ruleset::Arcade: return MovementKindDetail::Arcade(command, pattern);
	case BalanceRules::Ruleset::Uni2:   return MovementKindDetail::ByCommand(command);
	default:                            return MovementKindDetail::Uni1(command);
	}
}

// The arcade never writes MoveCode, which is how the other versions say a normal or special is out.
inline bool IsUnmarkedMove(BalanceRules::Ruleset ruleset, const PlayerState::State& state)
{
	return ruleset == BalanceRules::Ruleset::Arcade && state.command != 0 && !state.cancelFree;
}
