#pragma once

// Convention the compiler gave to some of the game's own functions: ecx and edx as in fastcall, the third
// argument on the stack and cleaned by the caller.
inline int RegisterCall(void* function, void* first, const void* second, const void* third)
{
	int result = 0;

	__asm
	{
		push third
		mov edx, second
		mov ecx, first
		call function
		add esp, 4
		mov result, eax
	}

	return result;
}
