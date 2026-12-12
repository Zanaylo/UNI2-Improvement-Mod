#pragma once

#include <d3d9.h>

#include <cstddef>
#include <cstdint>

namespace ShaderPack
{
	struct Bytecode
	{
		const void* data;
		size_t size;
		uint64_t key;
	};

	void Refresh();

	int Count();
	const char* GetName(int index);

	int GetSelected();
	void Select(int index);

	IDirect3DPixelShader9* Acquire(IDirect3DDevice9* device);
	Bytecode GetBytecode12();

	void OnDeviceLost();
	void Shutdown();

	bool IsCompilerAvailable();
	const char* GetFolderPath();
	const char* GetStatusText();
}
