#include <windows.h>

#include <cstdio>

extern "C" BOOL WINAPI _DllMainCRTStartup(HINSTANCE module, DWORD reason, LPVOID reserved);
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved);

// The CRT entry also runs the global destructors when the process ends. By then the AMD driver no longer accepts
// Direct3D 12 objects being released: every exit on Direct3D 12 crashed in amdxc32.dll with 0xC0000409.
extern "C" BOOL WINAPI ModuleEntry(HINSTANCE module, DWORD reason, LPVOID reserved)
{
	const bool processIsEnding = reason == DLL_PROCESS_DETACH && reserved != nullptr;

	if (!processIsEnding)
		return _DllMainCRTStartup(module, reason, reserved);

	const BOOL result = DllMain(module, reason, reserved);
	_flushall();
	return result;
}
