#include "Overlay/Panels/Direct3D12Panel.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/Text/Language.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/Device/DgVoodoo.h"
#include "D3D9/Device/Dxvk.h"
#include "D3D9/FrameReplay/FrameReplay.h"
#include "D3D9/Present12/FramePrediction.h"
#include "D3D9/Present12/OwnPresenter.h"
#include "Overlay/Widgets/UiText.h"

#include <Windows.h>
#include <imgui.h>

namespace {

using UiText::Good;
using UiText::Help;
using UiText::Muted;
using UiText::Warn;

constexpr DWORD kRateWindowMs = 1000;
constexpr double kMillisecondsPerSecond = 1000.0;

struct PredictedRate
{
	DWORD measuredAt;
	long predicted;
	double perSecond;
};

PredictedRate g_rate = {};

void Pick(RendererChoice::Renderer renderer)
{
	D3D9On12::Choose(renderer);

	if (renderer != RendererChoice::Renderer_D3D12)
		return;

	Dxvk::SetEnabled(false);
	DgVoodoo::SetEnabled(false);
}

void DrawRendererChoice()
{
	ImGui::SeparatorText(Tr("Renderer"));

	const RendererChoice::Renderer chosen = D3D9On12::Chosen();

	if (ImGui::RadioButton(TrLabel("Direct3D 9 (the game's own)"), chosen == RendererChoice::Renderer_D3D9))
		Pick(RendererChoice::Renderer_D3D9);

	if (ImGui::RadioButton(TrLabel("Direct3D 12 (test)"), chosen == RendererChoice::Renderer_D3D12))
		Pick(RendererChoice::Renderer_D3D12);

	Help("Direct3D 12 draws the game through the mod and shows it the way DXVK does, so in a borderless "
		"window Windows can skip its compositor. Predicted frames need it. Turns DXVK and dgVoodoo off. "
		"Restart the game to apply. Game default: Direct3D 9.");

	const bool running = D3D9On12::PresentsItself();

	if ((chosen == RendererChoice::Renderer_D3D12) != running)
	{
		Warn("Restart the game to apply.");
		return;
	}

	if (running)
		Good("Running on Direct3D 12.");
	else
		Muted("Running on Direct3D 9.");
}

void UpdateRate()
{
	const DWORD now = GetTickCount();
	const long predicted = OwnPresenter::PictureCounts().predicted;
	const DWORD elapsed = now - g_rate.measuredAt;

	if (g_rate.measuredAt != 0 && elapsed < kRateWindowMs)
		return;

	g_rate.perSecond = g_rate.measuredAt == 0 ? 0.0
		: (predicted - g_rate.predicted) * kMillisecondsPerSecond / elapsed;
	g_rate.predicted = predicted;
	g_rate.measuredAt = now;
}

void DrawWhyNotRunning(const char* failure)
{
	if (failure[0] == '\0')
	{
		Muted("Starting.");
		return;
	}

	Warn("Not running yet: %s", failure);
}

void DrawPredictionState()
{
	if (!D3D9On12::PresentsItself())
	{
		Muted("Needs Direct3D 12.");
		return;
	}

	if (!OwnPresenter::ScreenOutrunsTicks())
	{
		Muted("Your screen runs at %d Hz. Predicted frames need more than 60 Hz.", OwnPresenter::RefreshRate());
		return;
	}

	if (!g_modVals.predictFrames)
		return;

	if (!FramePrediction::IsOn())
	{
		DrawWhyNotRunning(FramePrediction::FailureText());
		return;
	}

	if (FrameReplay::ModEffectsBlockPrediction())
	{
		Warn("Paused: an active shader pack or mod effect cannot be predicted yet.");
		return;
	}

	UpdateRate();
	Good("%.0f predicted frames a second on a %d Hz screen.", g_rate.perSecond, OwnPresenter::RefreshRate());
	if (!D3D9On12::IsNative())
		Muted("Steam's FPS counter still only shows on the game's own frames, so it can flicker.");
}

void DrawPredictedFrames()
{
	ImGui::SeparatorText(Tr("Predicted frames"));

	ImGui::BeginDisabled(!D3D9On12::PresentsItself());

	if (ImGui::Checkbox(TrLabel("Predict frames above 60 Hz"), &g_modVals.predictFrames))
		Settings::SaveInt("Video", "PredictFrames", g_modVals.predictFrames ? 1 : 0);

	ImGui::EndDisabled();

	Help("The game makes 60 frames a second. On a faster screen this fills the refreshes in between with "
		"the last frame moved ahead: characters, effects and camera. The game and your inputs do not change. "
		"Needs Direct3D 12. Game default: off.");

	DrawPredictionState();
}

}

void Direct3D12Panel::Draw()
{
	DrawRendererChoice();
	ImGui::Spacing();
	DrawPredictedFrames();
}
