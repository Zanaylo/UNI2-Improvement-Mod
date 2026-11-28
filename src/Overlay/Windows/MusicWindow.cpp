#include "Overlay/Windows/MusicWindow.h"

#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

#include <algorithm>

namespace {

constexpr float kScreenShare = 0.85f;
constexpr float kWidest = 1600.0f;
constexpr float kTallest = 950.0f;

}

MusicWindow::MusicWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void MusicWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = std::min(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = std::min(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(720.0f, 480.0f), ImVec2(FLT_MAX, FLT_MAX));
}

void MusicWindow::Draw()
{
	m_panel.Draw();
}

void MusicWindow::OnClosed()
{
	m_panel.OnClosed();
}
