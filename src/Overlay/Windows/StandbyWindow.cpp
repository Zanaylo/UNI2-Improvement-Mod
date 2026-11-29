#include "Overlay/Windows/StandbyWindow.h"

#include "Core/Boot/Standby.h"
#include "Core/info.h"
#include "Overlay/Framework/WindowManager.h"
#include "Overlay/Widgets/Cards.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Web/UpdateCheck.h"
#include "Core/Text/Language.h"

#include <imgui.h>

namespace {

constexpr float kWidth = 460.0f;

}

StandbyWindow::StandbyWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
	Open();
}

void StandbyWindow::BeforeDraw()
{
	const ImGuiIO& io = ImGui::GetIO();

	ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_FirstUseEver,
		ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(Ui::Scaled(kWidth, 0.0f), ImGuiCond_FirstUseEver);
}

void StandbyWindow::Draw()
{
	if (Standby::GameAge() == GameBuild::Age::Older)
		DrawOlderGame();
	else
		DrawWaiting();

	ImGui::Spacing();
	DrawUpdateState();

	ImGui::Spacing();
	ImGui::TextDisabled("%s", TrFormat("Game version this mod supports: %s", UNI2_IM_SUPPORTED_GAME_VERSION).c_str());
}

void StandbyWindow::DrawWaiting() const
{
	ImGui::TextWrapped("%s", Tr("UNI2 was updated. The mod is off until its update for this game version comes out."));
	ImGui::Spacing();
	UiText::Muted("Nothing to do for now: the game runs normally, and the mod looks for its update every 15 minutes "
		"and lets you know here.");
}

void StandbyWindow::DrawOlderGame() const
{
	Cards::Problem("This copy of UNI2 is older than the version the mod supports. Update the game in Steam: the mod "
		"stays off until then.");
}

void StandbyWindow::DrawUpdateState() const
{
	if (UpdateCheck::IsChecking())
	{
		UiText::Muted("Looking for a mod update...");
		return;
	}

	if (UpdateCheck::HasNewer())
	{
		UiText::Good("Version %s is out.", UpdateCheck::GetLatestVersion());

		if (ImGui::Button(TrLabel("See the update")))
			WindowManager::GetInstance().OpenUpdateNotifier();

		return;
	}

	if (UpdateCheck::HasAnswer())
		UiText::Muted("No update yet.");
	else
		UiText::Muted("%s", UpdateCheck::GetStatusText());

	if (ImGui::Button(TrLabel("Check now")))
		UpdateCheck::Refresh();
}
