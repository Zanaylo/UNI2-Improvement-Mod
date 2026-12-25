#pragma once

namespace RendererChoice
{
	enum Renderer
	{
		Renderer_D3D9,
		Renderer_D3D9On12,
		Renderer_D3D12,
		Renderer_D3D11
	};

	Renderer Parse(const char* text);
	const char* Name(Renderer renderer);
	const char* Label(Renderer renderer);
	bool ReplacesRuntime(Renderer renderer);
	bool UsesDirect3D11(Renderer renderer);
	bool PresentsItself(Renderer renderer);
}
