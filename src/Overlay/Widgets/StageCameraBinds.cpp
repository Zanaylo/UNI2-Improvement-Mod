#include "Overlay/Widgets/StageCameraBinds.h"

#include "Core/Config/keycodes.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/Text/Language.h"
#include "Game/Stages/StageCamera.h"
#include "Overlay/Widgets/UiScale.h"

#include <Windows.h>
#include <imgui.h>

namespace {

bool g_capturing = false;
ImGuiID g_captureOwner = 0;

void PollCapture(ImGuiID owner)
{
	if (!g_capturing || g_captureOwner != owner)
		return;

	KeyboardCapture::SetKeyCaptureActive(true);
	const int pressed = PollPressedKey();
	if (pressed == 0 || IsModifierKey(pressed))
		return;

	if (pressed != VK_ESCAPE)
		StageCamera::SetToggleKey(pressed);

	StageCameraBinds::CancelCapture();
}

}

void StageCameraBinds::CancelCapture()
{
	if (!g_capturing)
		return;

	g_capturing = false;
	g_captureOwner = 0;
	KeyboardCapture::SetKeyCaptureActive(false);
}

void StageCameraBinds::Draw()
{
	const ImGuiID owner = ImGui::GetID("##stagecam_owner");
	PollCapture(owner);

	const bool active = StageCamera::IsActive();
	const bool canActivate = active || StageCamera::CanActivate();

	ImGui::BeginDisabled(!canActivate);
	if (ImGui::Button(active ? TrLabel("Exit camera mode##stagecam") : TrLabel("Camera mode##stagecam")))
		StageCamera::RequestActive(!active);
	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip(Tr(canActivate
			? "Closes the menu and locks keyboard & mouse so you can fly around the stage with WASD and the mouse. Press Esc to exit."
			: "Available offline during a match or training."));
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!canActivate);
	if (ImGui::Button(TrLabel("Reset position##stagecam")))
		StageCamera::ResetCurrent();
	ImGui::EndDisabled();

	const bool capturingHere = g_capturing && g_captureOwner == owner;
	const int key = StageCamera::ToggleKey();

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(Tr("Toggle key:"));
	ImGui::SameLine();
	ImGui::TextUnformatted(capturingHere ? Tr("press a key") : (key != 0 ? GetNameFromVirtualKey(key) : Tr("none")));
	ImGui::SameLine();

	if (ImGui::SmallButton(capturingHere ? TrLabel("Cancel##stagecam") : TrLabel("Change##stagecam")))
	{
		if (capturingHere)
		{
			CancelCapture();
		}
		else
		{
			g_capturing = true;
			g_captureOwner = owner;
			KeyboardCapture::SetKeyCaptureActive(true);
		}
	}

	ImGui::SameLine();
	if (ImGui::SmallButton(TrLabel("Clear##stagecam")))
	{
		if (capturingHere)
			CancelCapture();
		StageCamera::SetToggleKey(0);
	}

	float speed = StageCamera::Speed();
	Ui::SetItemWidth(160.0f);
	if (ImGui::SliderFloat(TrLabel("Move speed##stagecam"), &speed, StageCamera::kMinSpeed, StageCamera::kMaxSpeed,
		"%.2fx"))
	{
		StageCamera::SetSpeed(speed);
	}
	if (ImGui::IsItemDeactivatedAfterEdit())
		StageCamera::SaveSpeed();

	float sensitivity = StageCamera::Sensitivity();
	Ui::SetItemWidth(160.0f);
	if (ImGui::SliderFloat(TrLabel("Mouse sensitivity##stagecam"), &sensitivity,
		StageCamera::kMinSensitivity, StageCamera::kMaxSensitivity, "%.2fx"))
	{
		StageCamera::SetSensitivity(sensitivity);
	}
	if (ImGui::IsItemDeactivatedAfterEdit())
		StageCamera::SaveSensitivity();

	bool invertY = StageCamera::InvertY();
	if (ImGui::Checkbox(TrLabel("Invert mouse Y##stagecam"), &invertY))
		StageCamera::SetInvertY(invertY);

	ImGui::TextWrapped("%s", Tr("WASD move  |  Q/E or C/Space down/up  |  Mouse look  |  Wheel FOV  |  T/G horizon  |  R reset  |  Shift/Ctrl fast/slow  |  Esc exit"));
}
