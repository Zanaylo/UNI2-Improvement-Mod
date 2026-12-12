#include "D3D9/Post/HlslCompiler.h"

#include "Core/logger.h"

namespace {

HMODULE g_module = nullptr;
HlslCompiler::CompileFn g_compile = nullptr;
HlslCompiler::ReflectFn g_reflect = nullptr;
bool g_tried = false;

}

HlslCompiler::CompileFn HlslCompiler::Compile()
{
	if (g_tried)
		return g_compile;

	g_tried = true;
	g_module = LoadLibraryA("d3dcompiler_47.dll");

	if (g_module == nullptr)
		g_module = LoadLibraryA("d3dcompiler_43.dll");

	if (g_module == nullptr)
	{
		LOG("[HlslCompiler] no d3dcompiler on this system, user shaders are unavailable");
		return nullptr;
	}

	g_compile = reinterpret_cast<CompileFn>(GetProcAddress(g_module, "D3DCompile"));
	g_reflect = reinterpret_cast<ReflectFn>(GetProcAddress(g_module, "D3DReflect"));

	if (g_compile == nullptr)
		LOG("[HlslCompiler] d3dcompiler loaded but has no D3DCompile export");

	return g_compile;
}

HlslCompiler::ReflectFn HlslCompiler::Reflect()
{
	return Compile() != nullptr ? g_reflect : nullptr;
}

void HlslCompiler::Unload()
{
	if (g_module == nullptr)
		return;

	FreeLibrary(g_module);
	g_module = nullptr;
	g_compile = nullptr;
	g_reflect = nullptr;
	g_tried = false;
}
