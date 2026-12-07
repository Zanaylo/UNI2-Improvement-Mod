#pragma once

namespace RendererChoice
{
	enum Renderer
	{
		Renderer_D3D9,
		Renderer_D3D9On12,
		Renderer_D3D12
	};

	Renderer Parse(const char* text);
	const char* Name(Renderer renderer);
	bool UsesD3D9On12(Renderer renderer);
	bool PresentsItself(Renderer renderer);
}
