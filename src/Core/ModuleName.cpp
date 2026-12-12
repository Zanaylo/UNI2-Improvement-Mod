#include "Core/ModuleName.h"

#include <Windows.h>

#include <cstring>

std::string ModuleNameOf(const void* address)
{
	HMODULE module = nullptr;
	char path[MAX_PATH] = {};
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		static_cast<const char*>(address), &module) || GetModuleFileNameA(module, path, MAX_PATH) == 0)
		return "unknown";

	const char* leaf = strrchr(path, '\\');
	return leaf != nullptr ? leaf + 1 : path;
}
