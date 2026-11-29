#include "Overlay/Widgets/PaletteCardFace.h"

#include "Overlay/Widgets/PaletteThumbnails.h"
#include "Overlay/Widgets/UiScale.h"

namespace {

constexpr float kCardPicture = 96.0f;
constexpr float kCardInset = 4.0f;
constexpr float kRounding = 4.0f;

}

ImVec2 PaletteCardFace::CellSize()
{
	const float height = Ui::Scaled(kCardPicture) + Ui::Scaled(kCardInset) * 2.0f + ImGui::GetTextLineHeightWithSpacing();

	return ImVec2(Ui::Scaled(kCardWidth), height);
}

PaletteCardFace::Picture PaletteCardFace::Draw(ImDrawList* draw, PaletteThumbnails& thumbnails, int chara,
	const uint8_t* rgba, const char* name, const ImVec2& corner, const ImVec2& cell, ImGuiCol highlight)
{
	const ImVec2 end(corner.x + cell.x, corner.y + cell.y);

	if (highlight != kNoHighlight)
		draw->AddRectFilled(corner, end, ImGui::GetColorU32(highlight), kRounding);

	const float inset = Ui::Scaled(kCardInset);
	const float side = Ui::Scaled(kCardPicture);
	const ImVec2 picture(corner.x + inset, corner.y + inset);
	const ImVec2 pictureEnd(picture.x + side, picture.y + side);

	draw->AddRectFilled(picture, pictureEnd, kPictureBackdrop);

	if (chara >= 0 && rgba != nullptr)
		thumbnails.DrawCard(draw, chara, rgba, picture, ImVec2(side, side));

	const ImVec2 nameSize = ImGui::CalcTextSize(name);
	const float nameLeft = nameSize.x < cell.x ? corner.x + (cell.x - nameSize.x) * 0.5f : corner.x;
	const float nameTop = pictureEnd.y + inset;

	draw->PushClipRect(ImVec2(corner.x, nameTop), end, true);
	draw->AddText(ImVec2(nameLeft, nameTop), ImGui::GetColorU32(ImGuiCol_Text), name);
	draw->PopClipRect();

	return { picture, pictureEnd, side };
}
