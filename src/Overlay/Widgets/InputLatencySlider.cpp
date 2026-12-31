#include "Overlay/Widgets/InputLatencySlider.h"

#include "Core/Text/Language.h"
#include "Hooks/InputLatency.h"
#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

namespace {

constexpr float kSliderWidth = 160.0f;

float g_beforeClick = 0.0f;

bool HoversSlider()
{
	const ImVec2 from = ImGui::GetCursorScreenPos();
	const ImVec2 to(from.x + ImGui::CalcItemWidth(), from.y + ImGui::GetFrameHeight());

	return ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(from, to);
}

// ImGui only opens a slider for typing on Ctrl+click, so a double click is handed to it as one.
bool SliderWithTyping(const char* label, float* milliseconds, bool typing)
{
	ImGuiIO& io = ImGui::GetIO();
	const bool ctrl = io.KeyCtrl;

	io.KeyCtrl = ctrl || typing;
	const bool changed = ImGui::SliderFloat(label, milliseconds, 0.0f, InputLatency::kMostMs, "%.1f ms",
		ImGuiSliderFlags_AlwaysClamp);
	io.KeyCtrl = ctrl;

	return changed;
}

}

void InputLatencySlider::Draw()
{
	float milliseconds = InputLatency::Milliseconds();

	Ui::SetItemWidth(kSliderWidth);

	const bool hovered = HoversSlider();
	const bool typing = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

	if (typing)
		milliseconds = g_beforeClick;
	else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		g_beforeClick = milliseconds;

	if (SliderWithTyping(TrLabel("Extra input delay"), &milliseconds, typing) || typing)
		InputLatency::SetMilliseconds(milliseconds);

	if (typing || ImGui::IsItemDeactivatedAfterEdit())
		InputLatency::Save();

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Your keyboard and controller reach the game this much later, to match the lag of "
			"another setup. One frame is 16.7 ms. Works offline and online, and only for you.\n"
			"Double-click to type a value.\nGame default: 0 ms."));
	}
}
