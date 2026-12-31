#pragma once

#include <algorithm>
#include <cstdint>

namespace CommandReaderRule
{
	constexpr int kRingSize = 120;
	constexpr int kDefaultWindow = 7;
	constexpr int kPatternSets = 3;
	constexpr int kPatternsPerSet = 8;
	constexpr int kStickShift = 20;
	constexpr uint32_t kButtonMask = 0xfffff;
	constexpr uint32_t kNeutral = 1;

	enum Kind : uint16_t
	{
		kPress = 0,
		kNegative = 10,
		kRotation = 11,
		kHeld = 12,
		kNeutralWindow = 13,
		kWindow = 14,
		kReleased = 15,
		kCharged = 16,
		kAnyNegative = 17,
		kOwnWindow = 18,
		kNever = 0xff
	};

	enum Has : uint32_t
	{
		kButtons = 1,
		kStick = 2,
		kStickNeutral = 4
	};

	struct Entry
	{
		int frames;
		uint32_t held;
		uint32_t pressed;
		uint32_t released;
		uint16_t charge[8];
	};

	struct Cell
	{
		uint32_t keys;
		uint32_t stick;
		uint16_t kind;
		uint16_t value;
	};

	struct Command
	{
		const Cell* begin;
		const Cell* end;
	};

	struct Dialect
	{
		// Only [cl-r] knows @L. [st] and UNIEL read it as button L plus directions, which nobody can press.
		bool ownWindow;
	};

	typedef Command (*PatternFn)(int set, int index);

	struct Request
	{
		bool mirrored;
		int late;
		PatternFn pattern;
		Dialect dialect;
	};

	struct Keys
	{
		uint32_t buttons;
		uint32_t stick;
		uint32_t has;
	};

	class Cursor
	{
	public:
		Cursor(const Entry* entries, int index)
			: m_entries(entries), m_index(index), m_frames(entries[index].frames)
		{
		}

		const Entry& Now() const
		{
			return m_entries[m_index];
		}

		bool IsEmpty() const
		{
			return Now().frames == 0;
		}

		void Back()
		{
			++m_frame;
			++m_total;

			if (m_frame < m_frames)
				return;

			OlderEntry();
			m_frame = 0;
		}

		bool OlderEntry()
		{
			if (m_depth == kRingSize - 1)
				return false;

			m_index = m_index == 0 ? kRingSize - 1 : m_index - 1;
			++m_depth;
			m_frames = Now().frames;
			return true;
		}

		bool TryBack()
		{
			const bool last = m_frame + 1 >= m_frames && m_depth == kRingSize - 1;
			Back();
			return !last;
		}

		void Forward()
		{
			if (m_total == 0)
				return;

			--m_frame;
			--m_total;

			if (m_frame >= 0)
				return;

			if (m_depth != 0)
			{
				m_index = m_index == kRingSize - 1 ? 0 : m_index + 1;
				--m_depth;
				m_frames = Now().frames;
			}

			m_frame = m_frames - 1;
		}

	private:
		const Entry* m_entries;
		int m_index;
		int m_depth = 0;
		int m_frame = 0;
		int m_frames;
		int m_total = 0;
	};

	struct Search
	{
		bool first;
		int window;
		int minimum;
		bool alone;
		int follow;
		int neutral;
	};

	inline uint32_t MirrorStick(uint32_t stick, bool mirrored)
	{
		if (!mirrored)
			return stick;

		constexpr uint8_t kMirrored[] = { 0, 3, 2, 1, 6, 5, 4, 9, 8, 7 };
		uint32_t result = 0;

		for (int direction = 0; direction < 10; ++direction)
		{
			if (direction != 5 && (stick >> direction & 1) != 0)
				result |= 1u << kMirrored[direction];
		}

		return result;
	}

	inline Keys Unpack(const Cell& cell, bool mirrored)
	{
		Keys keys = { cell.keys >> 12, MirrorStick(cell.keys & 0xfff, mirrored), 0 };

		keys.has = (keys.buttons != 0 ? kButtons : 0) | (keys.stick != 0 ? kStick : 0) |
			((keys.stick & kNeutral) != 0 ? kStickNeutral : 0);
		return keys;
	}

	inline bool HoldsAny(const Entry& entry, const Keys& keys)
	{
		return (entry.held & keys.buttons & kButtonMask) != 0 || (keys.stick & entry.held >> kStickShift) != 0;
	}

	inline void Follow(Cursor& cursor, Search& search, const Keys& keys, const Keys& previous, int index)
	{
		if (search.first || index == 0)
			return;

		if ((previous.has & (kButtons | kStick)) == kStick)
		{
			if ((keys.has & (kButtons | kStick)) == kButtons)
				cursor.Forward();

			if ((keys.has & kButtons) == 0 && ((keys.has | previous.has) & kStickNeutral) != 0)
				search.follow = 2;

			return;
		}

		if ((previous.has & (kButtons | kStick)) == kButtons && (keys.has & (kButtons | kStick)) == kStick)
		{
			cursor.Forward();
			search.follow = 1;
		}
	}

	inline int PressWindow(const Search& search)
	{
		int window = search.window;

		if (search.follow != 0)
		{
			window >>= 1;

			if (!search.first)
				window = (std::max)(window, 6);
		}

		return window;
	}

	inline bool FindPress(Cursor& cursor, const Search& search, const Keys& keys, const Keys& previous)
	{
		const int window = PressWindow(search);
		uint32_t buttons = keys.buttons;
		uint32_t stick = keys.stick;
		int away = 0;
		int neutral = 0;

		for (int age = 0;; cursor.Back())
		{
			const Entry& entry = cursor.Now();

			if (entry.frames == 0)
				return false;

			buttons &= ~(entry.pressed & kButtonMask);

			if (stick != 0)
			{
				const bool pressedOnly = !search.alone && search.first && (keys.has & kButtons) == 0;
				const uint32_t now = (pressedOnly ? entry.pressed : entry.held) >> kStickShift;

				if (search.follow == 2 && search.neutral != 0xff)
				{
					const bool leftBoth = (keys.stick & now) == 0 && (previous.stick & now) == 0;
					away = leftBoth ? away + 1 : 0;

					if (away > 1)
						return false;
				}

				if (search.neutral != 0 && (keys.has & kButtons) == 0 && (previous.has & kButtons) == 0)
				{
					neutral = (now & kNeutral) != 0 ? neutral + 1 : 0;

					if (search.neutral <= neutral)
						return false;
				}

				if ((stick & now) != 0)
					stick = 0;
			}

			if (buttons == 0 && stick == 0)
				return true;

			if (search.first && stick != 0)
				buttons = keys.buttons;

			if (++age > window)
				return false;
		}
	}

	inline bool FindUnheld(Cursor cursor, const Search& search, const Keys& keys)
	{
		for (int held = 0;; ++held, cursor.Back())
		{
			if (cursor.IsEmpty())
				return false;

			if (!HoldsAny(cursor.Now(), keys))
				break;

			if (held > 10)
				return true;
		}

		int missing = 0;

		for (int held = 0;; cursor.Back())
		{
			if (cursor.IsEmpty())
				return false;

			if (HoldsAny(cursor.Now(), keys))
			{
				++held;
				missing = 0;
			}
			else if (missing++ > 9)
				return false;

			if (held > search.minimum)
				return true;
		}
	}

	inline bool FindNegative(Cursor& cursor, const Search& search, const Keys& keys, bool strict)
	{
		bool gap = false;
		bool sawGap = false;
		int held = 0;
		int missing = 0;
		int returns = 0;

		for (int left = search.window;; --left)
		{
			if (cursor.IsEmpty())
				return false;

			if (HoldsAny(cursor.Now(), keys))
			{
				if (gap && ++returns > 4)
					return false;

				gap = false;
				++held;
				missing = 0;
			}
			else if (left > 0)
			{
				held = 0;
				++missing;
			}
			else
			{
				if (strict || missing > 9)
					return false;

				gap = true;
				sawGap = true;
				++missing;
			}

			if (held > search.minimum)
			{
				if (!sawGap)
					return true;

				Cursor copy = cursor;
				return copy.TryBack() && !FindUnheld(copy, search, keys);
			}

			if (!cursor.TryBack())
				return false;
		}
	}

	template <typename Test>
	bool FindWithin(Cursor& cursor, int window, Test test)
	{
		for (int left = window;; --left, cursor.Back())
		{
			if (cursor.IsEmpty())
				return false;

			if (test(cursor.Now()))
				return true;

			if (left < 1)
				return false;
		}
	}

	inline bool FindHeld(Cursor& cursor, const Search& search, const Keys& keys)
	{
		return FindWithin(cursor, search.window, [&keys](const Entry& entry)
		{
			return (entry.held & keys.buttons & kButtonMask) == keys.buttons &&
				(keys.stick == 0 || (keys.stick & entry.held >> kStickShift) != 0);
		});
	}

	inline bool FindReleased(Cursor& cursor, const Search& search, const Keys& keys, uint32_t stick)
	{
		return FindWithin(cursor, search.window, [&keys, stick](const Entry& entry)
		{
			return (entry.released & keys.buttons & kButtonMask) == keys.buttons &&
				(keys.stick == 0 || (entry.released & keys.stick & kButtonMask) != 0) &&
				(stick == 0 || (stick & entry.held >> kStickShift) != 0);
		});
	}

	inline bool FindCharged(Cursor& cursor, const Search& search, const Keys& keys)
	{
		if (!FindWithin(cursor, search.window, [&keys](const Entry& entry)
			{
				return (entry.held & keys.buttons & kButtonMask) == keys.buttons;
			}))
		{
			return false;
		}

		constexpr int kNoCharge = 0xa2c2a;
		int charge = kNoCharge;

		for (int button = 0; button < 8; ++button)
		{
			if ((keys.buttons >> button & 1) != 0)
				charge = (std::min)(charge, static_cast<int>(cursor.Now().charge[button]));
		}

		cursor.OlderEntry();
		return charge != kNoCharge && charge > search.minimum;
	}

	inline bool Matches(const Command& command, Cursor cursor, const Request& request);

	inline bool FindRotation(Cursor& cursor, const Search& search, int set, const Request& request)
	{
		if (set < 0 || set >= kPatternSets)
			return false;

		for (int left = search.window;; --left, cursor.Back())
		{
			for (int index = 0; index < kPatternsPerSet; ++index)
			{
				const Request nested = { false, left, request.pattern, request.dialect };

				if (Matches(request.pattern(set, index), cursor, nested))
					return true;
			}

			if (left < 1)
				return false;
		}
	}

	inline bool KnowsEveryCell(const Command& command, Dialect dialect)
	{
		if (dialect.ownWindow)
			return true;

		return std::none_of(command.begin, command.end, [](const Cell& cell) { return cell.kind == kOwnWindow; });
	}

	inline bool Matches(const Command& command, Cursor cursor, const Request& request)
	{
		if (command.begin == command.end || !KnowsEveryCell(command, request.dialect))
			return false;

		Search search = { true, request.late, 0, command.end - command.begin == 1, 0, 0 };
		int window = kDefaultWindow;
		Keys previous = {};

		for (const Cell* cell = command.begin; cell != command.end; ++cell)
		{
			const Keys keys = Unpack(*cell, request.mirrored);
			bool step = true;
			search.minimum = cell->value;
			search.follow = 0;

			switch (cell->kind)
			{
			case kNever:
				return true;
			case kPress:
				Follow(cursor, search, keys, previous, static_cast<int>(cell - command.begin));

				if (!FindPress(cursor, search, keys, previous))
					return false;
				break;
			case kNegative:
			case kAnyNegative:
				if (!FindNegative(cursor, search, keys, cell->kind != kNegative))
					return false;
				break;
			case kRotation:
				if (!FindRotation(cursor, search, cell->value - 1, request))
					return false;
				break;
			case kHeld:
				if (!FindHeld(cursor, search, keys))
					return false;
				break;
			case kReleased:
				if (!FindReleased(cursor, search, keys, MirrorStick(cell->stick & 0xfff, request.mirrored)))
					return false;
				break;
			case kCharged:
				if (!FindCharged(cursor, search, keys))
					return false;
				break;
			case kNeutralWindow:
				search.neutral = (std::max)(static_cast<int>(cell->value), 1);
				step = false;
				break;
			case kWindow:
				window = (std::max)(static_cast<int>(cell->value), 1);
				step = false;
				break;
			case kOwnWindow:
				search.window = (std::max)(static_cast<int>(cell->value), 1);
				step = false;
				break;
			default:
				break;
			}

			previous = cell->kind == kPress ? keys : Keys{};

			if (step)
			{
				cursor.Back();
				search.first = false;
			}

			if (!search.first)
				search.window = window;
		}

		return true;
	}
}
