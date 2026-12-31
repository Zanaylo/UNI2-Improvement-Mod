#include "Overlay/Panels/ConfigPanel.h"

#include "Overlay/Widgets/UiScale.h"

#include "Core/Config/Features.h"
#include "Core/Config/Hotkeys.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Config/keycodes.h"
#include "Core/Input/BackgroundKeyboard.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/Input/PadInput.h"
#include "Core/info.h"
#include "Core/utils.h"
#include "D3D9/Draw/ColourAlpha.h"
#include "Game/Battle/KeyboardSeat.h"
#include "Game/Battle/ScreenShake.h"
#include "Game/Display/HudOpacity.h"
#include "Game/Display/InputHistoryView.h"
#include "Game/Display/OpacitySteps.h"
#include "Game/Engine/OnlineState.h"
#include "Overlay/Framework/WindowManager.h"
#include "Overlay/Hud/NotificationBar.h"
#include "Overlay/Hud/Toast.h"
#include "Overlay/Panels/GraphicsPanel.h"
#include "Overlay/Panels/ModulesPanel.h"
#include "Overlay/Panels/PalettesPanel.h"
#include "Overlay/Panels/ProfilesPanel.h"
#include "Overlay/Widgets/InputLatencySlider.h"
#include "Overlay/Widgets/LanguageCombo.h"
#include "Overlay/Widgets/StageCameraBinds.h"
#include "Overlay/Widgets/UiText.h"
#include "Addons/AddonUpdateCheck.h"
#include "Web/UpdateCheck.h"
#include "Core/Text/Language.h"

#include <Windows.h>
#include <imgui.h>
#include <string>

namespace {

constexpr int kFunctionRow = Hotkeys::Action_Count;
constexpr int kSaveSlotRowBase = kFunctionRow + 1;

int g_bindCapture = -1;
bool g_bindPad = false;

void SetBindCapture(int index, bool pad)
{
	g_bindCapture = index;
	g_bindPad = pad;
	KeyboardCapture::SetKeyCaptureActive(index >= 0 && !pad);
}

void DrawKeyboardTab();
void DrawHudTab();
void DrawConfigSection();
void DrawConfigGeneralTab();
void DrawKeybindsTab();
void CaptureBind();
void DrawFunctionBinds();
void DrawBindRow(Hotkeys::Action action);
void DrawSaveSlotBinds();
void DrawBindConflicts();

void DrawBackgroundKeyboard()
{
	ImGui::Spacing();

	ImGui::BeginDisabled(!BackgroundKeyboard::IsAvailable());

	bool background = BackgroundKeyboard::IsEnabled();
	if (ImGui::Checkbox(TrLabel("Keep the keyboard working when the game is in the background"), &background))
		BackgroundKeyboard::SetEnabled(background);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("The game stops reading the keyboard when you click another window. Turn this "
			"on and your keys keep reaching it, even while you type somewhere else.\n"
			"Controllers always work in the background."));
	}

	ImGui::EndDisabled();
}

void DrawKeyboardTab()
{
	ImGui::TextWrapped(Tr("The game puts the keyboard and the first controller on the same side, so in "
		"local versus they control the same character. Pick a side for the keyboard here and the "
		"controller moves to the other one. Your key settings are not changed."));

	ImGui::Spacing();

	if (!KeyboardSeat::IsAvailable())
	{
		ImGui::TextDisabled(Tr("The game is not mapped yet."));
		return;
	}

	const int seats[] = { KeyboardSeat::Seat_Default, KeyboardSeat::Seat_P1, KeyboardSeat::Seat_P2 };
	const int current = KeyboardSeat::GetSeat();

	Ui::SetItemWidth(160.0f);

	if (ImGui::BeginCombo(TrLabel("Keyboard plays"), KeyboardSeat::GetSeatName(current)))
	{
		for (int seat : seats)
		{
			if (ImGui::Selectable(KeyboardSeat::GetSeatName(seat), seat == current))
				KeyboardSeat::SetSeat(seat);
		}

		ImGui::EndCombo();
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Game default leaves the keyboard where the game puts it.\n"
			"1P and 2P keep your keys as they are and move the controller to the other side."));
	}

	bool route = KeyboardSeat::GetRouteSides();
	if (ImGui::Checkbox(TrLabel("Hold the side during a match"), &route))
		KeyboardSeat::SetRouteSides(route);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Keeps you on the side you picked for the whole match. When off, the game "
			"decides who goes where and only the controller moves."));
	}

	ImGui::Spacing();
	ImGui::TextWrapped(Tr("If a second keyboard player is set up in the game's options, those keys "
		"will work on the controller's side. Set Keyboard Player Number to 1 there to turn them off."));

	DrawBackgroundKeyboard();

	ImGui::Spacing();
	ImGui::TextDisabled("%s", KeyboardSeat::GetStatus());

	if (OnlineState::IsOnline())
		ImGui::TextDisabled(Tr("Online: the sides are left alone until the match ends."));
}

void DrawHudOpacityRow(HudLayers::Element element)
{
	int percent = HudOpacity::Percent(element);

	Ui::SetItemWidth(160.0f);

	if (ImGui::SliderInt(HudOpacity::Name(element), &percent, HudOpacity::Lowest(element), ColourAlpha::kOpaque,
		"%d%%"))
	{
		HudOpacity::SetPercent(element, percent / OpacitySteps::kStep * OpacitySteps::kStep);
	}

	if (ImGui::IsItemDeactivatedAfterEdit())
		HudOpacity::Save(element);

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", HudOpacity::Info(element));
}

void DrawInputHistorySettings()
{
	ImGui::SeparatorText(Tr("Input history"));

	bool behind = InputHistoryView::IsBehind();

	if (ImGui::Checkbox(TrLabel("Behind the characters"), &behind))
		InputHistoryView::SetBehind(behind);

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(Tr("Draws the input list behind the characters instead of over them.\nGame default: over them."));

	int rows = InputHistoryView::Rows();

	Ui::SetItemWidth(160.0f);

	if (ImGui::SliderInt(TrLabel("Rows"), &rows, InputHistoryView::kGameRows, InputHistoryView::kMostRows))
		InputHistoryView::SetRows(rows);

	if (ImGui::IsItemDeactivatedAfterEdit())
		InputHistoryView::SaveRows();

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("How many inputs the list shows. More rows are drawn smaller, so the list keeps "
			"the same height.\nGame default: 16."));
	}
}

void DrawHudTab()
{
	ImGui::TextWrapped(Tr("How solid each part of the screen is during a fight. 100%% is the game as it is. "
		"Also in the game's menu under Option, Display, Improvement Mod - HUD Opacity."));

	ImGui::Spacing();

	for (int element = 0; element < HudLayers::Element_COUNT; ++element)
		DrawHudOpacityRow(static_cast<HudLayers::Element>(element));

	DrawInputHistorySettings();
}

void DrawConfigSection()
{
	if (!ImGui::BeginTabBar("##config"))
		return;

	if (ImGui::BeginTabItem(TrLabel("General")))
	{
		DrawConfigGeneralTab();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Keybinds")))
	{
		DrawKeybindsTab();
		ImGui::EndTabItem();
	}
	else
	{
		SetBindCapture(-1, false);
		StageCameraBinds::CancelCapture();
	}

	if (ImGui::BeginTabItem(TrLabel("Keyboard")))
	{
		DrawKeyboardTab();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Hud")))
	{
		DrawHudTab();
		ImGui::EndTabItem();
	}

	if (Features::Shows(FeatureCatalog::Id_Palettes) && ImGui::BeginTabItem(TrLabel("Palette")))
	{
		PalettesPanel::DrawSettings();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Modules")))
	{
		ModulesPanel::Draw();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Profiles")))
	{
		ProfilesPanel::Draw();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
}

void DrawConfigGeneralTab()
{
	ImGui::Text("%s %s%s", UNI2_IM_NAME, UNI2_IM_VERSION, UNI2_IM_BUILD_TAG);
	ImGui::Text(Tr("%.1f FPS"), ImGui::GetIO().Framerate);

	LanguageCombo::Draw();

	if (ImGui::Checkbox(TrLabel("Check for updates on start"), &g_modVals.checkForUpdates))
		Settings::SaveInt("Mod", "CheckForUpdates", g_modVals.checkForUpdates ? 1 : 0);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Checks GitHub once for a newer release when the game starts. Nothing is "
			"downloaded unless you ask."));
	}

	ImGui::BeginDisabled(UpdateCheck::IsChecking());

	if (ImGui::Button(TrLabel("Check now")))
		UpdateCheck::Refresh();

	ImGui::EndDisabled();

	if (UpdateCheck::HasNewer())
	{
		ImGui::SameLine();

		if (ImGui::Button(TrLabel("Show the update")))
			WindowManager::GetInstance().OpenUpdateNotifier();
	}

	UiText::Muted("%s", UpdateCheck::GetStatusText());

	if (ImGui::Checkbox(TrLabel("Check for add-on updates on start"), &g_modVals.checkAddonUpdates))
		Settings::SaveInt("Mod", "CheckAddonUpdates", g_modVals.checkAddonUpdates ? 1 : 0);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Runs a lightweight background check when UNI2 starts and notifies you if any installed add-ons have updates available."));
	}

	ImGui::BeginDisabled(AddonUpdateCheck::IsChecking());

	if (ImGui::Button(TrLabel("Check add-ons now")))
		AddonUpdateCheck::CheckNow();

	ImGui::EndDisabled();

	if (AddonUpdateCheck::HasUpdates())
	{
		ImGui::SameLine();

		if (ImGui::Button(TrLabel("Show add-on updates")))
			AddonUpdateCheck::OpenPopup();
	}

	UiText::Muted("%s", AddonUpdateCheck::GetStatusText().c_str());

	if (ImGui::Checkbox(TrLabel("Streamer mode"), &g_modVals.streamerMode))
	{
		Settings::SaveInt("Overlay", "StreamerMode", g_modVals.streamerMode ? 1 : 0);
		if (g_modVals.streamerMode)
		{
			NotificationBar::Clear();
			Toast::Clear();
		}
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Hides all mod and add-on visuals on screen (GekkoNet status, toasts, top bar, "
			"update popups, HUD overlays) and disables custom music, stages, colours, voices, portraits, and "
			"mod packs while keeping netcode active. Press %s 4 times quickly to open this window while on."),
			GetNameFromVirtualKey(g_modVals.toggleOverlayKey));
	}

	if (g_modVals.streamerMode)
	{
		UiText::Muted("Press %s 4 times quickly to open this window while Streamer mode is on.",
			GetNameFromVirtualKey(g_modVals.toggleOverlayKey));
	}

	if (g_modVals.streamerMode != Features::IsStreamerModeFrozen())
		UiText::Warn("Restart the game to finish hiding or restoring in-game menu tabs, custom music, stages, colours, and mods.");

	if (ImGui::Checkbox(TrLabel("Show hitboxes and frame meter in the pause menu"),
		&g_modVals.drawWhilePaused))
	{
		Settings::SaveInt("Overlay", "DrawWhileGamePaused", g_modVals.drawWhilePaused ? 1 : 0);
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("The hitboxes and frame meter normally hide when you open the game's pause "
			"menu. Turn this on to keep them on screen while the match is paused."));
	}

	bool& blockMouse = WindowManager::GetInstance().GetBlockGameMouse();
	if (ImGui::Checkbox(TrLabel("Block mouse input to the game"), &blockMouse))
		Settings::SaveInt("Overlay", "BlockGameMouse", blockMouse ? 1 : 0);

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(Tr("The game ignores the mouse, so clicking the overlay never affects it.\n"
			"Saved as soon as it changes."));

	InputLatencySlider::Draw();

	int shake = ScreenShake::GetIntensity();

	ImGui::BeginDisabled(!ScreenShake::IsAvailable());

	Ui::SetItemWidth(160.0f);

	if (ImGui::SliderInt(TrLabel("Screen shake strength"), &shake, 0, ScreenShake::kFullPercent,
		"%d%%"))
		ScreenShake::SetIntensity(shake);

	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		g_modVals.screenShake = ScreenShake::GetIntensity();
		Settings::SaveInt("Video", "ScreenShake", g_modVals.screenShake);
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Scales every screen shake in the game (Wald's walk, heavy hits, "
			"cutscenes). Shakes keep their length and timing and only move less. 100%% is the "
			"game's default and 0 turns shaking off."));
	}

	ImGui::EndDisabled();

	if (!ScreenShake::IsAvailable())
		UiText::Warn("%s", ScreenShake::StatusText());

	if (ImGui::Checkbox(TrLabel("Advanced stage options"), &g_modVals.advancedStages))
		Settings::SaveInt("Stages", "AdvancedOptions", g_modVals.advancedStages ? 1 : 0);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Shows Light and Size on the stage list, and the placement sliders under "
			"it. Light only affects glowing (additive) parts, which UNI2's stages do not have. "
			"The right Size is different on every stage."));
	}

	GraphicsPanel::DrawOverlayAppearance();

	ImGui::SeparatorText(Tr("Holding the next-frame key"));

	Ui::SetItemWidth(160.0f);
	ImGui::SliderInt(TrLabel("Wait before repeating"), &g_modVals.stepRepeatDelayMs, 0, 1000, "%d ms");
	if (ImGui::IsItemDeactivatedAfterEdit())
		Settings::SaveInt("Training", "StepRepeatDelayMs", g_modVals.stepRepeatDelayMs);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("How long to hold the key before it starts stepping by itself. A tap always "
			"steps one frame."));
	}

	Ui::SetItemWidth(160.0f);
	ImGui::SliderInt(TrLabel("Between steps"), &g_modVals.stepRepeatIntervalMs, 16, 500, "%d ms");
	if (ImGui::IsItemDeactivatedAfterEdit())
		Settings::SaveInt("Training", "StepRepeatIntervalMs", g_modVals.stepRepeatIntervalMs);

	if (ImGui::IsItemHovered())
	{

		ImGui::SetTooltip(Tr("Time between steps while the key is held (%d a second). It rounds to "
			"whole frames, so at 60 Hz anything from 34 to 49 ms steps every third frame."),
			1000 / (g_modVals.stepRepeatIntervalMs > 0 ? g_modVals.stepRepeatIntervalMs : 1));
	}

}

void DrawKeybindsTab()
{
	if (g_bindCapture >= 0)
		CaptureBind();

	DrawFunctionBinds();

	if (ImGui::BeginTable("##keybinds", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn(Tr("What"));
		ImGui::TableSetupColumn(Tr("Key"));
		ImGui::TableSetupColumn(Tr("Pad"));
		ImGui::TableSetupColumn("");
		ImGui::TableHeadersRow();

		for (int i = 0; i < Hotkeys::Action_Count; ++i)
			DrawBindRow(static_cast<Hotkeys::Action>(i));

		ImGui::EndTable();
	}

	DrawSaveSlotBinds();

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Camera mode"));
	StageCameraBinds::Draw();

	ImGui::Spacing();
	if (g_bindCapture >= 0)
		ImGui::TextDisabled("%s", g_bindPad ? Tr("Press a pad button, or Escape to cancel.")
			: Tr("Press the key you want, or Escape to cancel."));
	else
		ImGui::TextDisabled(Tr("Saved to UNI2_IM.ini as soon as something is bound."));

	DrawBindConflicts();
}

void CaptureBind()
{
	if (!g_bindPad)
		KeyboardCapture::SetKeyCaptureActive(true);

	const int pressed = PollPressedKey();

	if (pressed == VK_ESCAPE)
	{
		SetBindCapture(-1, false);
		return;
	}

	if (g_bindPad)
	{
		const int button = PadInput::PollPressedButton();

		if (button == PadInput::kNone)
			return;

		if (g_bindCapture == kFunctionRow)
			Hotkeys::SetFunctionButton(button);
		else if (g_bindCapture >= 0 && g_bindCapture < Hotkeys::Action_Count)
			Hotkeys::SetPadButton(static_cast<Hotkeys::Action>(g_bindCapture), button);

		SetBindCapture(-1, false);
		return;
	}

	if (pressed == 0)
		return;

	if (g_bindCapture == kFunctionRow)
	{
		Hotkeys::SetFunctionKey(pressed);
		SetBindCapture(-1, false);
		return;
	}

	if (IsModifierKey(pressed))
		return;

	if (g_bindCapture >= kSaveSlotRowBase && g_bindCapture < kSaveSlotRowBase + Hotkeys::kSaveSlotCount)
	{
		Hotkeys::SetSaveSlotKey(g_bindCapture - kSaveSlotRowBase, pressed);
		SetBindCapture(-1, false);
		return;
	}

	if (g_bindCapture >= 0 && g_bindCapture < Hotkeys::Action_Count)
	{
		const Hotkeys::Action action = static_cast<Hotkeys::Action>(g_bindCapture);
		const bool ctrlHeld = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
		const bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

		Hotkeys::SetKey(action, pressed, Hotkeys::GetKeyNeedsFunction(action), ctrlHeld, shiftHeld);
	}

	SetBindCapture(-1, false);
}

void DrawFunctionBinds()
{
	ImGui::TextUnformatted(Tr("Function"));
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("hold it with another key or button for shortcuts"));

	const bool keyCapturing = g_bindCapture == kFunctionRow && !g_bindPad;
	const bool padCapturing = g_bindCapture == kFunctionRow && g_bindPad;

	const int key = Hotkeys::GetFunctionKey();

	ImGui::PushID("function");

	if (ImGui::SmallButton(keyCapturing ? TrLabel("Cancel") : TrLabel("Change key")))
		SetBindCapture(keyCapturing ? -1 : kFunctionRow, false);

	ImGui::SameLine();
	ImGui::TextUnformatted(keyCapturing ? Tr("press a key")
		: (key != 0 ? GetNameFromVirtualKey(key) : Tr("none")));

	ImGui::SameLine();

	if (ImGui::SmallButton(padCapturing ? TrLabel("Cancel##pad") : TrLabel("Change button")))
		SetBindCapture(padCapturing ? -1 : kFunctionRow, true);

	ImGui::SameLine();
	ImGui::TextUnformatted(padCapturing ? Tr("press a button")
		: PadInput::GetButtonName(Hotkeys::GetFunctionButton()));

	ImGui::SameLine();
	ImGui::TextDisabled(PadInput::IsConnected() ? "(pad found)" : "(no pad)");

	ImGui::PopID();

	if (key == 0)
		ImGui::TextDisabled(Tr("Without a function key, a keyboard bind marked Fn cannot fire."));
}

void DrawBindRow(Hotkeys::Action action)
{
	const bool keyCapturing = g_bindCapture == action && !g_bindPad;
	const bool padCapturing = g_bindCapture == action && g_bindPad;

	const int key = Hotkeys::GetKey(action);

	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(Tr(Hotkeys::GetLabel(action)));

	ImGui::TableNextColumn();
	ImGui::PushID(Hotkeys::GetSettingKey(action));

	ImGui::TextUnformatted(keyCapturing ? Tr("press a key")
		: (key != 0 ? GetNameFromVirtualKey(key) : Tr("none")));

	ImGui::SameLine();

	bool needsFunction = Hotkeys::GetKeyNeedsFunction(action);
	bool needsCtrl = Hotkeys::GetKeyNeedsCtrl(action);
	bool needsShift = Hotkeys::GetKeyNeedsShift(action);

	if (ImGui::Checkbox(TrLabel("Fn"), &needsFunction))
		Hotkeys::SetKey(action, key, needsFunction, needsCtrl, needsShift);

	ImGui::SameLine();

	if (ImGui::Checkbox(TrLabel("Ctrl"), &needsCtrl))
		Hotkeys::SetKey(action, key, needsFunction, needsCtrl, needsShift);

	ImGui::SameLine();

	if (ImGui::Checkbox(TrLabel("Shift"), &needsShift))
		Hotkeys::SetKey(action, key, needsFunction, needsCtrl, needsShift);

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(padCapturing ? Tr("press a button")
		: PadInput::GetButtonName(Hotkeys::GetPadButton(action)));

	ImGui::TableNextColumn();

	if (ImGui::SmallButton(keyCapturing ? TrLabel("Cancel") : TrLabel("Key")))
		SetBindCapture(keyCapturing ? -1 : action, false);

	ImGui::SameLine();

	if (ImGui::SmallButton(padCapturing ? TrLabel("Cancel##pad") : TrLabel("Pad")))
		SetBindCapture(padCapturing ? -1 : action, true);

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Clear")))
	{
		Hotkeys::SetKey(action, 0, false, false, false);
		Hotkeys::SetPadButton(action, PadInput::kNone);
	}

	ImGui::PopID();
}

void DrawSaveSlotCell(int slot)
{
	const int captureId = kSaveSlotRowBase + slot;
	const bool capturing = g_bindCapture == captureId && !g_bindPad;
	const int key = Hotkeys::GetSaveSlotKey(slot);

	ImGui::PushID(captureId);

	ImGui::TableNextColumn();
	ImGui::Text(Tr("Slot %d"), slot + 1);

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(capturing ? Tr("press a key")
		: (key != 0 ? GetNameFromVirtualKey(key) : Tr("none")));

	ImGui::TableNextColumn();
	if (ImGui::SmallButton(capturing ? TrLabel("Cancel") : TrLabel("Key")))
		SetBindCapture(capturing ? -1 : captureId, false);

	ImGui::SameLine();
	if (ImGui::SmallButton(TrLabel("Clear")))
		Hotkeys::SetSaveSlotKey(slot, 0);

	ImGui::PopID();
}

void DrawSaveSlotBinds()
{
	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	ImGui::TextUnformatted(Tr("Save state slots (Training)"));
	ImGui::TextDisabled(Tr("Combine modifiers with a slot key to select, save or load directly."));

	if (ImGui::BeginTable("##saveslot_mods", 3,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn(Tr("Action"));
		ImGui::TableSetupColumn(Tr("Modifiers"));
		ImGui::TableSetupColumn(Tr("Example"));
		ImGui::TableHeadersRow();

		const int exampleKey = Hotkeys::GetSaveSlotKey(0);

		for (int i = 0; i < Hotkeys::SaveSlotAction_Count; ++i)
		{
			const Hotkeys::SaveSlotAction action = static_cast<Hotkeys::SaveSlotAction>(i);
			bool enabled = Hotkeys::GetSaveSlotActionEnabled(action);
			unsigned mods = Hotkeys::GetSaveSlotActionMods(action);

			bool useFn = (mods & Hotkeys::Mod_Fn) != 0;
			bool useCtrl = (mods & Hotkeys::Mod_Ctrl) != 0;
			bool useShift = (mods & Hotkeys::Mod_Shift) != 0;
			bool useAlt = (mods & Hotkeys::Mod_Alt) != 0;

			ImGui::TableNextRow();
			ImGui::PushID(Hotkeys::GetSaveSlotActionSettingKey(action));

			ImGui::TableNextColumn();
			ImGui::TextUnformatted(Tr(Hotkeys::GetSaveSlotActionLabel(action)));

			ImGui::TableNextColumn();
			bool changed = ImGui::Checkbox(TrLabel("On"), &enabled);

			ImGui::SameLine();
			ImGui::BeginDisabled(!enabled);
			changed |= ImGui::Checkbox(TrLabel("Fn"), &useFn);
			ImGui::SameLine();
			changed |= ImGui::Checkbox(TrLabel("Ctrl"), &useCtrl);
			ImGui::SameLine();
			changed |= ImGui::Checkbox(TrLabel("Shift"), &useShift);
			ImGui::SameLine();
			changed |= ImGui::Checkbox(TrLabel("Alt"), &useAlt);
			ImGui::EndDisabled();

			if (changed)
			{
				unsigned nextMods = Hotkeys::Mod_None;
				if (useFn) nextMods |= Hotkeys::Mod_Fn;
				if (useCtrl) nextMods |= Hotkeys::Mod_Ctrl;
				if (useShift) nextMods |= Hotkeys::Mod_Shift;
				if (useAlt) nextMods |= Hotkeys::Mod_Alt;
				Hotkeys::SetSaveSlotAction(action, enabled, nextMods);
				mods = Hotkeys::GetSaveSlotActionMods(action);
			}

			ImGui::TableNextColumn();
			if (!enabled)
			{
				ImGui::TextDisabled("%s", Tr("Off"));
			}
			else
			{
				char example[48] = {};
				Hotkeys::FormatShortcut(exampleKey, mods, example, sizeof(example));
				ImGui::TextUnformatted(example);
			}

			ImGui::PopID();
		}

		ImGui::EndTable();
	}

	ImGui::Spacing();
	ImGui::TextUnformatted(Tr("Slot keys"));
	ImGui::SameLine();
	if (ImGui::SmallButton("F1-F10"))
		Hotkeys::ApplySaveSlotPreset(Hotkeys::SaveSlotPreset_FKeys);
	ImGui::SameLine();
	if (ImGui::SmallButton("1-0"))
		Hotkeys::ApplySaveSlotPreset(Hotkeys::SaveSlotPreset_Digits);
	ImGui::SameLine();
	if (ImGui::SmallButton("Num1-Num0"))
		Hotkeys::ApplySaveSlotPreset(Hotkeys::SaveSlotPreset_Numpad);
	ImGui::SameLine();
	if (ImGui::SmallButton(TrLabel("Clear all")))
		Hotkeys::ApplySaveSlotPreset(Hotkeys::SaveSlotPreset_Clear);

	if (ImGui::BeginTable("##saveslot_keys", 6,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		const int half = Hotkeys::kSaveSlotCount / 2;
		for (int row = 0; row < half; ++row)
		{
			ImGui::TableNextRow();
			DrawSaveSlotCell(row);
			DrawSaveSlotCell(row + half);
		}
		ImGui::EndTable();
	}
}

void DrawBindConflicts()
{
	const ImVec4 warnColour(0.95f, 0.55f, 0.45f, 1.0f);

	auto actionMods = [](Hotkeys::Action action) -> unsigned
	{
		unsigned mods = Hotkeys::Mod_None;
		if (Hotkeys::GetKeyNeedsFunction(action)) mods |= Hotkeys::Mod_Fn;
		if (Hotkeys::GetKeyNeedsCtrl(action)) mods |= Hotkeys::Mod_Ctrl;
		if (Hotkeys::GetKeyNeedsShift(action)) mods |= Hotkeys::Mod_Shift;
		return mods;
	};

	for (int i = 0; i < Hotkeys::Action_Count; ++i)
	{
		const Hotkeys::Action mine = static_cast<Hotkeys::Action>(i);
		const int myKey = Hotkeys::GetKey(mine);
		if (myKey == 0)
			continue;

		const unsigned myMods = actionMods(mine);

		for (int k = i + 1; k < Hotkeys::Action_Count; ++k)
		{
			const Hotkeys::Action theirs = static_cast<Hotkeys::Action>(k);
			if (Hotkeys::GetKey(theirs) != myKey || actionMods(theirs) != myMods)
				continue;

			char shortcut[48] = {};
			Hotkeys::FormatShortcut(myKey, myMods, shortcut, sizeof(shortcut));
			ImGui::TextColored(warnColour, Tr("%s and %s are both %s."),
				Tr(Hotkeys::GetLabel(mine)), Tr(Hotkeys::GetLabel(theirs)), shortcut);
		}

		for (int sa = 0; sa < Hotkeys::SaveSlotAction_Count; ++sa)
		{
			const Hotkeys::SaveSlotAction slotAction = static_cast<Hotkeys::SaveSlotAction>(sa);
			if (!Hotkeys::GetSaveSlotActionEnabled(slotAction))
				continue;

			const unsigned slotMods = Hotkeys::GetSaveSlotActionMods(slotAction);
			if (slotMods != myMods)
				continue;

			for (int slot = 0; slot < Hotkeys::kSaveSlotCount; ++slot)
			{
				if (Hotkeys::GetSaveSlotKey(slot) != myKey)
					continue;

				char shortcut[48] = {};
				Hotkeys::FormatShortcut(myKey, myMods, shortcut, sizeof(shortcut));
				ImGui::TextColored(warnColour, Tr("%s and %s (Slot %d) are both %s."),
					Tr(Hotkeys::GetLabel(mine)), Tr(Hotkeys::GetSaveSlotActionLabel(slotAction)),
					slot + 1, shortcut);
			}
		}
	}

	bool anySlotKey = false;
	for (int s = 0; s < Hotkeys::kSaveSlotCount; ++s)
	{
		const int keyA = Hotkeys::GetSaveSlotKey(s);
		if (keyA == 0)
			continue;
		anySlotKey = true;

		for (int t = s + 1; t < Hotkeys::kSaveSlotCount; ++t)
		{
			if (Hotkeys::GetSaveSlotKey(t) == keyA)
			{
				ImGui::TextColored(warnColour, Tr("Slot %d and Slot %d use the same key (%s)."),
					s + 1, t + 1, GetNameFromVirtualKey(keyA));
			}
		}
	}

	if (anySlotKey)
	{
		for (int i = 0; i < Hotkeys::SaveSlotAction_Count; ++i)
		{
			const Hotkeys::SaveSlotAction a = static_cast<Hotkeys::SaveSlotAction>(i);
			if (!Hotkeys::GetSaveSlotActionEnabled(a))
				continue;

			for (int k = i + 1; k < Hotkeys::SaveSlotAction_Count; ++k)
			{
				const Hotkeys::SaveSlotAction b = static_cast<Hotkeys::SaveSlotAction>(k);
				if (!Hotkeys::GetSaveSlotActionEnabled(b))
					continue;

				if (Hotkeys::GetSaveSlotActionMods(a) == Hotkeys::GetSaveSlotActionMods(b))
				{
					ImGui::TextColored(warnColour, Tr("%s and %s use the same modifiers."),
						Tr(Hotkeys::GetSaveSlotActionLabel(a)), Tr(Hotkeys::GetSaveSlotActionLabel(b)));
				}
			}
		}
	}
}

}

void ConfigPanel::Draw()
{
	DrawConfigSection();
}

void ConfigPanel::Hide()
{
	SetBindCapture(-1, false);
}
