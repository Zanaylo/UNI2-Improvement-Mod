#pragma once

#include <cstddef>

namespace UpscaleFilter
{
	enum Kind
	{
		Kind_Off = 0,
		Kind_Bicubic = 1,
		Kind_Lanczos = 2,
		Kind_Easu = 3,
		Kind_COUNT
	};

	struct Bytecode
	{
		const void* data;
		size_t size;
	};

	int Clamp(int kind);

	const char* GetName(int kind);
	const char* Describe(int kind);

	const void* GetBytecode(int kind);
	Bytecode GetBytecode12(int kind);
	bool WantsLinear(int kind);
}
