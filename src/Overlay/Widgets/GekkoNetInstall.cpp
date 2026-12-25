#include "Overlay/Widgets/GekkoNetInstall.h"

#include "Addons/AddonManager.h"
#include "Addons/AddonUpdateCheck.h"
#include "Core/Text/Language.h"
#include "Overlay/Widgets/Cards.h"
#include "Overlay/Widgets/GekkoNetCardRule.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

namespace {

using GekkoNetCardRule::Phase;

constexpr const char* kAddonId = "gekkonet";
constexpr const char* kRepoUrl = "https://github.com/Zanaylo/Uni2-GekkoNet-Addon";

Phase CurrentPhase()
{
	return GekkoNetCardRule::Judge(AddonManager::Find(kAddonId) != nullptr, AddonUpdateCheck::LastInstall(),
		AddonUpdateCheck::UpdateOf(kAddonId));
}

const char* ButtonLabel(Phase phase)
{
	if (GekkoNetCardRule::OffersUpdate(phase))
		return TrLabel("Update");

	return GekkoNetCardRule::IsLit(phase) ? TrLabel("Install GekkoNet") : TrLabel("Installed");
}

void DrawButton(Phase phase)
{
	ImGui::BeginDisabled(AddonUpdateCheck::IsUpdating());
	const bool clicked = ImGui::Button(ButtonLabel(phase));
	ImGui::EndDisabled();

	if (!clicked)
		return;

	if (GekkoNetCardRule::OffersUpdate(phase))
	{
		AddonUpdateCheck::Update(kAddonId);
		return;
	}

	AddonUpdateCheck::Install(kRepoUrl);
}

void DrawStatus(Phase phase)
{
	switch (phase)
	{
	case Phase::Installing:
	case Phase::Updating:
		UiText::Muted("Downloading GekkoNet...");
		return;
	case Phase::InstallFailed:
		UiText::Warn("The download failed. Check your connection and try again.");
		return;
	case Phase::UpdateFailed:
		UiText::Warn("The update failed. Try again.");
		return;
	case Phase::UpdateAvailable:
		UiText::Good("Update available");
		return;
	case Phase::InstalledNeedsRestart:
		UiText::Good("GekkoNet is installed. Restart UNI2 to use it.");
		return;
	case Phase::UpdatedNeedsRestart:
		UiText::Good("GekkoNet is updated. Restart UNI2 to use the new version.");
		return;
	default:
		return;
	}
}

}

void GekkoNetInstall::Draw()
{
	const Cards::Scope card("##gekkonet_install");

	if (!card)
		return;

	const Phase phase = CurrentPhase();

	ImGui::BeginDisabled(!GekkoNetCardRule::IsLit(phase));
	ImGui::TextUnformatted("GekkoNet");
	UiText::Muted("Another rollback netcode for online matches. Both players need it.");
	DrawButton(phase);
	ImGui::EndDisabled();

	DrawStatus(phase);
}
