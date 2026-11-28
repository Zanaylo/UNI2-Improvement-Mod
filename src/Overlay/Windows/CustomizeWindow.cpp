#include "Overlay/Windows/CustomizeWindow.h"

#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>

namespace {

constexpr float kScreenShare = 0.80f;
constexpr float kWidest = 1120.0f;
constexpr float kTallest = 760.0f;
constexpr float kMinWidth = 680.0f;
constexpr float kMinHeight = 460.0f;

}

CustomizeWindow::CustomizeWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void CustomizeWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = (std::min)(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(kMinWidth, kMinHeight), ImVec2(FLT_MAX, FLT_MAX));
}

void CustomizeWindow::Draw()
{
	m_panel.Draw();
}

void CustomizeWindow::OnClosed()
{
	m_panel.OnClosed();
}
