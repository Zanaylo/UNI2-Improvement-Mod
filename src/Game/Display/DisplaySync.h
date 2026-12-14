#pragma once

#include <cstdint>

namespace DisplaySync
{
	void OnFrame();
	void OnPresenting();
	void OnPresented();

	bool GetTimingInfo(double& outRefreshHz, int& outRefreshesPerFrame);
	void SetPhaseOffsetNs(int64_t offsetNs);

	const char* GetStatusText();
}
