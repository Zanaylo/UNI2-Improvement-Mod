#pragma once

namespace WallRecoverRule
{
	struct Span
	{
		int left;
		int right;
	};

	struct Victim
	{
		bool stunned;
		bool airborne;
		bool allowed;
		bool inThrow;
		int hitstop;
	};

	constexpr bool Touches(int x, const Span& walls)
	{
		return x <= walls.left || x >= walls.right;
	}

	constexpr bool MayRecover(const Victim& victim)
	{
		return victim.stunned && victim.airborne && victim.allowed && !victim.inThrow && victim.hitstop == 0;
	}
}
