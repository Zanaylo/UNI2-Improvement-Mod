#pragma once

namespace MenuFrameRate
{
	bool Install();
	void OnFrame();
	bool IsActive120();
	const char* StatusText();
}
