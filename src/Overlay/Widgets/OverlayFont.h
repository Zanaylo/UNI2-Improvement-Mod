#pragma once

#include <string>

namespace OverlayFont
{
	void Load();
	std::string FacePath();

	const char* GetStatusText();
	const char* GetFallbackText();
}
