#pragma once

#include <Windows.h>

namespace WindowMessages
{
	bool HasClientMousePosition(UINT message);
	bool IsMouseMessage(UINT message);
	bool IsKeyboardMessage(UINT message);
	bool IsButtonDown(UINT message);
}
