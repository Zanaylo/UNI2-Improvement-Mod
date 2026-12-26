#include "Overlay/Panels/PatchOptions.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Game/Patches/GamePatches.h"
#include "Overlay/Hud/PaletteNameRule.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

namespace {

constexpr float kPaletteNamesWidth = 150.0f;

const char* PaletteNamesText(int mode)
{
	switch (mode)
	{
	case PaletteNameRule::Mode_Uni1:
		return Tr("UNI1 versions");
	case PaletteNameRule::Mode_Always:
		return Tr("Always");
	default:
		return Tr("Off");
	}
}

void DrawPaletteNames()
{
	const int current = g_modVals.paletteNames;
	int picked = current;

	Ui::SetItemWidth(kPaletteNamesWidth);

	if (ImGui::BeginCombo(TrLabel("Palette names"), PaletteNamesText(current)))
	{
		for (int mode = 0; mode < PaletteNameRule::Mode_COUNT; ++mode)
		{
			if (ImGui::Selectable(PaletteNamesText(mode), mode == current))
				picked = mode;

			ComboNav::KeepSelectedInView(mode == current);
		}

		ImGui::EndCombo();
	}

	if (picked == current)
		picked = ComboNav::WheelTarget(current, PaletteNameRule::Mode_COUNT);

	UiText::Help("Shows each player's palette name and colors below the health bar during matches, as UNI1 did. "
		"Default: UNI1 versions.");

	if (picked == current)
		return;

	g_modVals.paletteNames = picked;
	Settings::SaveInt("MatchHud", "PaletteNames", picked);
}

void DrawVersionName()
{
	bool shown = g_modVals.versionName != 0;

	if (ImGui::Checkbox(TrLabel("Version name"), &shown))
	{
		g_modVals.versionName = shown ? 1 : 0;
		Settings::SaveInt("MatchHud", "VersionName", g_modVals.versionName);
	}

	UiText::Help("Shows UNIB, UNIEL, UNIST or UNICLR on screen during matches in those versions. Default: on.");
}

bool Toggle(const char* label, const char* help, bool& value)
{
	const bool changed = ImGui::Checkbox(TrLabel(label), &value);
	UiText::Help(help);

	return changed;
}

void DrawUni2Look()
{
	PatchVisuals::Choice choice = PatchLibrary::Visuals();
	bool effects = !choice.oldEffects;
	bool hud = !choice.oldHud;

	bool changed = Toggle(TrKey("UNI2 effects"), TrKey("Legacy game modes show UNI2's effects instead of the original ones. Only changes "
		"the look. Applies from the next match. Default: off."), effects);

	ImGui::SameLine();

	changed |= Toggle(TrKey("UNI2 HUD"), TrKey("Legacy game modes show UNI2's health bars and gauges instead of the original ones. "
		"Only changes the look. Applies from the next match. Default: off."), hud);

	if (!changed)
		return;

	choice.oldEffects = !effects;
	choice.oldHud = !hud;
	GamePatches::SetVisuals(choice);
}

}

void PatchOptions::DrawLegacy()
{
	DrawUni2Look();
	DrawPaletteNames();
	ImGui::SameLine();
	DrawVersionName();
}

void PatchOptions::DrawUni1Look()
{
	PatchVisuals::Choice choice = PatchLibrary::Visuals();

	bool changed = Toggle(TrKey("UNI1 effects"), TrKey("UNI2 shows the hit sparks, shields and special move effects of UNI1 [cl-r]. "
		"Characters UNI1 never had keep theirs. Only you see it. Applies from the next match. Default: off."),
		choice.uni1Effects);

	ImGui::SameLine();

	changed |= Toggle(TrKey("UNI1 HUD"), TrKey("UNI2 shows the health bars and gauges of UNI1 [cl-r]. Only you see it. Applies from "
		"the next match. Default: off."), choice.uni1Hud);

	if (changed)
		GamePatches::SetVisuals(choice);
}
