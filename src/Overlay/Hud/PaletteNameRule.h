#pragma once

#include "Game/Battle/BalanceRules.h"
#include "Palette/ColourSlots.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace PaletteNameRule
{
	enum Mode
	{
		Mode_Off = 0,
		Mode_Uni1,
		Mode_Always,
		Mode_COUNT
	};

	inline bool Shows(int mode, BalanceRules::Ruleset ruleset)
	{
		if (mode == Mode_Uni1)
			return ruleset != BalanceRules::Ruleset::Uni2;

		return mode == Mode_Always;
	}

	constexpr uint32_t kFadeInMs = 400;

	inline int FadeIn(uint32_t shownMs)
	{
		return shownMs >= kFadeInMs ? 255 : static_cast<int>(shownMs * 255 / kFadeInMs);
	}

	inline uint32_t Faded(uint32_t colour, int alpha)
	{
		return (colour & 0x00FFFFFF) | ((colour >> 24) * alpha / 255) << 24;
	}

	constexpr unsigned char kFirstPlain = 0x20;
	constexpr unsigned char kLastPlain = 0x7E;

	inline char PlainFromFullWidth(unsigned char lead, unsigned char trail)
	{
		if (lead == 0x82 && trail >= 0x4F && trail <= 0x58)
			return static_cast<char>('0' + trail - 0x4F);

		if (lead == 0x82 && trail >= 0x60 && trail <= 0x79)
			return static_cast<char>('A' + trail - 0x60);

		if (lead == 0x82 && trail >= 0x81 && trail <= 0x9A)
			return static_cast<char>('a' + trail - 0x81);

		if (lead != 0x81)
			return '\0';

		switch (trail)
		{
		case 0x40: return ' ';
		case 0x43: return ',';
		case 0x44: return '.';
		case 0x46: return ':';
		case 0x48: return '?';
		case 0x49: return '!';
		case 0x5E: return '/';
		case 0x66: return '\'';
		case 0x68: return '"';
		case 0x69: return '(';
		case 0x6A: return ')';
		case 0x7C: return '-';
		case 0x95: return '&';
		default: return '\0';
		}
	}

	inline bool BarText(const char* shiftJis, char* out, size_t size)
	{
		const unsigned char* from = reinterpret_cast<const unsigned char*>(shiftJis);
		size_t length = 0;

		for (; *from != 0; ++from)
		{
			char plain = static_cast<char>(*from);

			if (*from < kFirstPlain || *from > kLastPlain)
			{
				plain = PlainFromFullWidth(from[0], from[1]);
				++from;
			}

			if (plain == '\0' || length + 1 >= size)
				return false;

			out[length++] = plain;
		}

		out[length] = '\0';
		return length > 0;
	}

	inline bool IsCustomized(int colour)
	{
		return colour >= ColourSlots::kStockColours;
	}

	inline void Compose(int colour, const char* name, const char* file, char* out, size_t size)
	{
		if (file[0] == '\0' && IsCustomized(colour))
		{
			_snprintf_s(out, size, _TRUNCATE, "Custom Color %d", colour - ColourSlots::kStockColours + 1);
			return;
		}

		if (file[0] == '\0')
		{
			_snprintf_s(out, size, _TRUNCATE, "%03d %s", colour + 1, name);
			return;
		}

		const char* const dot = strrchr(file, '.');
		const size_t length = dot != nullptr ? static_cast<size_t>(dot - file) : strlen(file);
		strncpy_s(out, size, file, length < size ? length : size - 1);
	}
}
