#pragma once

#include <Windows.h>

namespace Device11
{
	void NoteUnsupported(const char* call);
	HRESULT Unsupported(const char* call);
	const char* TakeUnsupported();
}
