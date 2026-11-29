#pragma once

#include <imgui.h>

#include <cstdint>

class PaletteThumbnails;

namespace PaletteCardFace
{
	constexpr float kCardWidth = 104.0f;
	constexpr ImGuiCol kNoHighlight = -1;
	constexpr ImU32 kPictureBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);

	struct Picture
	{
		ImVec2 corner;
		ImVec2 end;
		float side;
	};

	ImVec2 CellSize();

	Picture Draw(ImDrawList* draw, PaletteThumbnails& thumbnails, int chara, const uint8_t* rgba, const char* name,
		const ImVec2& corner, const ImVec2& cell, ImGuiCol highlight);
}
