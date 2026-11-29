#pragma once

#include <Windows.h>

namespace Rml
{
	class Context;
	class TextInputHandler;
}

namespace RmlInput
{
	Rml::TextInputHandler* TextInput();
	void Forward(Rml::Context* context, HWND window, UINT message, WPARAM wParam, LPARAM lParam);
}
