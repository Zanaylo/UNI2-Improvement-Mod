#include "D3D9/Present12/FramePrediction.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "D3D9/Device/D3D9On12.h"
#include "D3D9/FrameReplay/FrameReplay.h"
#include "D3D9/Present12/OwnPresenter.h"
#include "D3D9/Present12/PredictionSwitch.h"

#include <cstdio>

namespace {

PredictionSwitch g_switch;
char g_failure[256] = "";

void Start()
{
	if (FrameReplay::StartPredicting(0))
	{
		g_switch.OnStarted();
		g_failure[0] = '\0';
		LOG("[FramePrediction] predicting pictures between ticks on a %d Hz screen", OwnPresenter::RefreshRate());
		return;
	}

	g_switch.OnStartFailed();
	sprintf_s(g_failure, "%s", FrameReplay::StatusText());
	LOG("[FramePrediction] could not start, trying again in %d frames: %s", PredictionSwitch::kRetryFrames, g_failure);
}

}

void FramePrediction::OnFrame()
{
	const bool ready = OwnPresenter::IsRunning() && OwnPresenter::ScreenOutrunsTicks();

	if (D3D9On12::IsNative())
	{
		const bool want = g_modVals.predictFrames && ready && FrameReplay::IsActive();
		if (want && (!g_switch.Owns() || !FrameReplay::IsPredictionEnabled()))
		{
			FrameReplay::SetPredictionEnabled(true, 0);
			g_switch.OnStarted();
			g_failure[0] = '\0';
			LOG("[FramePrediction] predicting pictures between ticks on a %d Hz screen", OwnPresenter::RefreshRate());
		}
		else if (!want && g_switch.Owns())
		{
			FrameReplay::SetPredictionEnabled(false, 0);
			g_switch.Next(false, false, false);
		}
		return;
	}

	const PredictionSwitch::Action action = g_switch.Next(g_modVals.predictFrames, ready, FrameReplay::IsActive());

	if (action == PredictionSwitch::Action::Stop)
	{
		FrameReplay::Stop();
		LOG("[FramePrediction] stopped: %s", g_modVals.predictFrames ? "the mod's presenter stopped" : "turned off");
		return;
	}

	if (action == PredictionSwitch::Action::Start)
		Start();
}

bool FramePrediction::IsOn()
{
	return g_switch.Owns();
}

const char* FramePrediction::FailureText()
{
	return g_failure;
}
