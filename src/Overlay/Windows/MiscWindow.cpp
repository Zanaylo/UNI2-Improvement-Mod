#include "Overlay/Windows/MiscWindow.h"

#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>

namespace {

constexpr float kScreenShare = 0.85f;
constexpr float kWidest = 1440.0f;
constexpr float kTallest = 880.0f;
constexpr float kSmallestWidth = 760.0f;
constexpr float kSmallestHeight = 480.0f;

}

MiscWindow::MiscWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void MiscWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = (std::min)(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(kSmallestWidth, kSmallestHeight),
		ImVec2(FLT_MAX, FLT_MAX));
}

void MiscWindow::Draw()
{
	m_panel.Draw();
}

void MiscWindow::OnClosed()
{
	m_panel.OnClosed();
}
