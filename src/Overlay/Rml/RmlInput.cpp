#include <RmlUi_Platform_Win32.h>

#include "Overlay/Rml/RmlInput.h"

namespace {

TextInputMethodEditor_Win32 g_textInput;

}

Rml::TextInputHandler* RmlInput::TextInput()
{
	return &g_textInput;
}

void RmlInput::Forward(Rml::Context* context, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	RmlWin32::WindowProcedure(context, g_textInput, window, message, wParam, lParam);
}
