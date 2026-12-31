#pragma once

#include "Game/Rulesets/Ruleset.h"

#include <cstdint>

namespace BossRules
{
	constexpr int kHilda = 10;
	constexpr int kNoSide = -1;
	constexpr int kSides = 2;
	constexpr int kHealthParts = 5;
	constexpr int kRatioParts = 4;

	// The game sends four bits of this field in rooms, replays and match starts and reads only 0..3 of it,
	// so a player without the mod sees the default.
	constexpr uint32_t kFlag = 8;

	struct Status
	{
		int32_t attackRate;
		int32_t health[kHealthParts];
		int32_t ratio[kRatioParts];

		bool operator==(const Status& other) const
		{
			for (int i = 0; i < kHealthParts; ++i)
			{
				if (health[i] != other.health[i])
					return false;
			}

			for (int i = 0; i < kRatioParts; ++i)
			{
				if (ratio[i] != other.ratio[i])
					return false;
			}

			return attackRate == other.attackRate;
		}
	};

	// Commented out in the arcade chr010_sc_0.txt, marked as the boss values.
	constexpr Status kBossHilda = { 115, { 10100, 6500, 0, 0, 0 }, { 75, 25, 0, 0 } };

	constexpr int32_t kGaugeLimit = 20000;
	constexpr int32_t kArcadeHildaGaugeLimit = 40000;

	inline int32_t GaugeLimit(Ruleset ruleset, int character)
	{
		return ruleset == Ruleset::Arcade && character == kHilda ? kArcadeHildaGaugeLimit : kGaugeLimit;
	}

	inline bool HasBoss(Ruleset ruleset, int character)
	{
		return ruleset == Ruleset::Arcade && character == kHilda;
	}

	inline bool IsBoss(Ruleset ruleset, int character, uint32_t extra)
	{
		return HasBoss(ruleset, character) && (extra & kFlag) != 0;
	}

	inline uint32_t Toggled(uint32_t extra)
	{
		return extra ^ kFlag;
	}

	inline uint32_t Outgoing(Ruleset ruleset, uint32_t extra)
	{
		return ruleset == Ruleset::Arcade ? extra : extra & ~kFlag;
	}

	class KeyPress
	{
	public:
		bool Pressed(bool down)
		{
			const bool pressed = down && !m_down;
			m_down = down;
			return pressed;
		}

	private:
		bool m_down = false;
	};

	// The game reads its battle keys with up to eight frames of input delay, so the same key may only
	// reach the confirm button some frames after the press that was taken here.
	class ConfirmGuard
	{
	public:
		void Arm()
		{
			m_frames = kFrames;
		}

		bool Blocks()
		{
			if (m_frames == 0)
				return false;

			--m_frames;
			return true;
		}

		static constexpr int kFrames = 10;

	private:
		int m_frames = 0;
	};

	class Keeper
	{
	public:
		Status Wanted(uintptr_t record, const Status& current, bool boss)
		{
			const bool ours = m_boss && record == m_record && current == kBossHilda;

			if (!ours)
				m_normal = current;

			m_record = record;
			m_boss = boss;
			return boss ? kBossHilda : m_normal;
		}

	private:
		uintptr_t m_record = 0;
		bool m_boss = false;
		Status m_normal = {};
	};

	struct Side
	{
		int character;
		int controller;
		bool picking;
	};

	inline int PickSide(int player, const Side& first, const Side& second)
	{
		if (player < 0 || player >= kSides)
			return kNoSide;

		const Side sides[kSides] = { first, second };

		for (int i = 0; i < kSides; ++i)
		{
			if (sides[i].controller == player && sides[i].picking && sides[i].character == kHilda)
				return i;
		}

		return kNoSide;
	}
}
