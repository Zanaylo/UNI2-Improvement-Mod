#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// The game's cursor art is white and gets its red from the colour of each part, and the training menu loads the same
// four frames for both players.
class CursorTint
{
public:
	static constexpr size_t kFrameParts = 0x20;
	static constexpr int kParts = 0x50;
	static constexpr size_t kPartColour = 0x2c;

	static uint32_t PlayerTwoColour(uint32_t colour)
	{
		const uint32_t red = (colour >> 16) & 0xff;
		const uint32_t green = (colour >> 8) & 0xff;
		const uint32_t blue = colour & 0xff;

		if (red <= green || red <= blue)
			return colour;

		const uint32_t lifted = red * kGreenOfBlue / 0xff;
		return (colour & 0xff000000u) | (blue << 16) | ((lifted > green ? lifted : green) << 8) | red;
	}

	void Paint(void* const* begin, void* const* end)
	{
		if (m_count != 0)
			return;

		for (void* const* frame = begin; frame != end; ++frame)
		{
			if (*frame != nullptr && strncmp(static_cast<const char*>(*frame), kMenuCursor, sizeof(kMenuCursor) - 1) == 0)
				PaintFrame(static_cast<uint8_t*>(*frame));
		}
	}

	void Restore()
	{
		for (int i = 0; i < m_count; ++i)
		{
			const Painted& part = m_painted[i];
			if (*part.colour == PlayerTwoColour(part.original))
				*part.colour = part.original;
		}

		m_count = 0;
	}

private:
	struct Painted
	{
		uint32_t* colour;
		uint32_t original;
	};

	static constexpr char kMenuCursor[] = "cursor960_ac_";
	static constexpr uint32_t kGreenOfBlue = 0x58;
	static constexpr int kCapacity = 96;

	void PaintFrame(uint8_t* frame)
	{
		uint8_t* const* const parts = reinterpret_cast<uint8_t* const*>(frame + kFrameParts);

		for (int i = 0; i < kParts && m_count < kCapacity; ++i)
		{
			if (parts[i] == nullptr)
				continue;

			uint32_t* const colour = reinterpret_cast<uint32_t*>(parts[i] + kPartColour);
			const uint32_t painted = PlayerTwoColour(*colour);

			if (painted == *colour)
				continue;

			m_painted[m_count++] = { colour, *colour };
			*colour = painted;
		}
	}

	Painted m_painted[kCapacity] = {};
	int m_count = 0;
};
