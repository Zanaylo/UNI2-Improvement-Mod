#include "D3D9/Device/RendererChoice.h"

#include <cctype>
#include <string>

namespace {

struct Entry
{
	RendererChoice::Renderer renderer;
	const char* name;
	const char* label;
};

constexpr Entry kEntries[] = {
	{ RendererChoice::Renderer_D3D9, "d3d9", "Direct3D 9" },
	{ RendererChoice::Renderer_D3D9On12, "d3d9on12", "Direct3D 9 on 12" },
	{ RendererChoice::Renderer_D3D12, "d3d12", "Direct3D 12" },
	{ RendererChoice::Renderer_D3D11, "d3d11", "Direct3D 11" },
};

std::string Normalised(const char* text)
{
	std::string normalised;

	for (const char* at = text; *at != '\0'; ++at)
	{
		if (!isspace(static_cast<unsigned char>(*at)))
			normalised += static_cast<char>(tolower(static_cast<unsigned char>(*at)));
	}

	return normalised;
}

const Entry& EntryOf(RendererChoice::Renderer renderer)
{
	for (const Entry& entry : kEntries)
	{
		if (entry.renderer == renderer)
			return entry;
	}

	return kEntries[0];
}

}

RendererChoice::Renderer RendererChoice::Parse(const char* text)
{
	if (text == nullptr)
		return Renderer_D3D9;

	const std::string normalised = Normalised(text);

	for (const Entry& entry : kEntries)
	{
		if (normalised == entry.name)
			return entry.renderer;
	}

	return Renderer_D3D9;
}

const char* RendererChoice::Name(Renderer renderer)
{
	return EntryOf(renderer).name;
}

const char* RendererChoice::Label(Renderer renderer)
{
	return EntryOf(renderer).label;
}

bool RendererChoice::ReplacesRuntime(Renderer renderer)
{
	return renderer != Renderer_D3D9;
}

bool RendererChoice::UsesDirect3D11(Renderer renderer)
{
	return renderer == Renderer_D3D11;
}

bool RendererChoice::PresentsItself(Renderer renderer)
{
	return renderer == Renderer_D3D12 || UsesDirect3D11(renderer);
}
