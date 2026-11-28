#include "Overlay/Widgets/ListRow.h"

#include <imgui.h>

bool ListRow::Begin(bool selected, float height)
{
	const ImVec2 start = ImGui::GetCursorPos();
	const bool clicked = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, height));

	if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
		ImGui::OpenPopup(kMenu);

	ImGui::SetCursorPos(start);
	return clicked;
}

void ListRow::Texts(const char* label, const char* detail, float wrapWidth)
{
	ImGui::BeginGroup();
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
	ImGui::TextUnformatted(label);
	ImGui::PopTextWrapPos();
	ImGui::TextDisabled("%s", detail);
	ImGui::EndGroup();
}
