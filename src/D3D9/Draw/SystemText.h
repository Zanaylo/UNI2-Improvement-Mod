#pragma once

#include <d3d9.h>

namespace SystemText
{
	struct Image
	{
		IDirect3DTexture9* texture;
		float width;
		float height;
		float u;
		float v;
	};

	struct Style
	{
		const char* face;
		unsigned codePage;
	};

	extern const Style kInterface;
	extern const Style kJapanese;

	bool Render(IDirect3DDevice9* device, const char* text, int pixelHeight, Image& out,
		const Style& style = kInterface);
	void Release();
}
