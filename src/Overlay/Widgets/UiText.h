#pragma once

#include <imgui.h>

namespace UiText
{
	void Help(const char* text);

	void Muted(const char* format, ...);
	void Warn(const char* format, ...);
	void Good(const char* format, ...);

	ImVec4 GoodColour();
}
