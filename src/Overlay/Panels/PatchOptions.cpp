#include "Overlay/Panels/PatchOptions.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Rulesets/Ruleset.h"
#include "Overlay/Hud/PaletteNameRule.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <algorithm>
#include <iterator>

namespace {

constexpr float kPaletteNamesWidth = 150.0f;
constexpr float kUni1VersionWidth = 150.0f;

constexpr PatchVisuals::Uni1Source kUni1Sources[] = { { Ruleset::Clr, false }, { Ruleset::St, false },
	{ Ruleset::Uniel, false }, { Ruleset::Arcade, false }, { Ruleset::Arcade, true } };

const char* Uni1SourceText(const PatchVisuals::Uni1Source& source)
{
	if (source.unfixed)
		return Tr("Arcade not fixed");

	return source.version == Ruleset::Arcade ? Tr("Arcade") : Rulesets::DisplayName(source.version);
}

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

bool DrawUni1Version(PatchVisuals::Uni1Source& source)
{
	const int count = static_cast<int>(std::size(kUni1Sources));
	const int current = static_cast<int>(std::find(kUni1Sources, kUni1Sources + count, source) - kUni1Sources);
	int picked = current;

	Ui::SetItemWidth(kUni1VersionWidth);

	if (ImGui::BeginCombo(TrLabel("UNI1 version"), Uni1SourceText(source)))
	{
		for (int i = 0; i < count; ++i)
		{
			if (ImGui::Selectable(Uni1SourceText(kUni1Sources[i]), i == current))
				picked = i;

			ComboNav::KeepSelectedInView(i == current);
		}

		ImGui::EndCombo();
	}

	if (picked == current)
		picked = ComboNav::WheelTarget(current, count);

	UiText::Help("The UNI1 version whose effects and HUD UNI2 shows. Characters that version did not have keep UNI2's. "
		"Arcade not fixed keeps the wrong pictures of the first conversion. Applies from the next match. Default: UNI1 [cl-r].");

	if (picked == current)
		return false;

	source = kUni1Sources[picked];
	return true;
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

	bool changed = Toggle(TrKey("UNI1 effects"), TrKey("UNI2 shows UNI1's hit sparks, shields and special move effects. "
		"Only you see it. Applies from the next match. Default: off."),
		choice.uni1Effects);

	ImGui::SameLine();

	changed |= Toggle(TrKey("UNI1 HUD"), TrKey("UNI2 shows UNI1's health bars and gauges. Only you see it. Applies from "
		"the next match. Default: off."), choice.uni1Hud);
	changed |= DrawUni1Version(choice.uni1Source);

	if (changed)
		GamePatches::SetVisuals(choice);
}
