#pragma once

#include <Windows.h>

namespace BitmapFile
{
	bool Write(const char* leaf, const void* pixels, int pitch, UINT width, UINT height);
}
