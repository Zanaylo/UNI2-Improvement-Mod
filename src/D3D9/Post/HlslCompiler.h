#pragma once

#include <Windows.h>
#include <d3dcompiler.h>

namespace HlslCompiler
{
	using CompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR,
		UINT, UINT, ID3DBlob**, ID3DBlob**);

	using ReflectFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, REFIID, void**);

	CompileFn Compile();
	ReflectFn Reflect();
	void Unload();
}
