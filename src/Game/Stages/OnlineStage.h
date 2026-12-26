#pragma once

namespace OnlineStage
{
	void Install();
	void OnFrame();

	int UseSharedStage(int stage);
	void ReleaseSharedStage();

	const char* StatusText();
}
