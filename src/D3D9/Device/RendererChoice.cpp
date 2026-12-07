#include "D3D9/Device/RendererChoice.h"

#include <cctype>
#include <cstring>
#include <string>

namespace {

constexpr const char* kD3D9 = "d3d9";
constexpr const char* kD3D9On12 = "d3d9on12";
constexpr const char* kD3D12 = "d3d12";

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

}

RendererChoice::Renderer RendererChoice::Parse(const char* text)
{
	if (text == nullptr)
		return Renderer_D3D9;

	const std::string normalised = Normalised(text);

	if (normalised == kD3D9On12)
		return Renderer_D3D9On12;

	if (normalised == kD3D12)
		return Renderer_D3D12;

	return Renderer_D3D9;
}

const char* RendererChoice::Name(Renderer renderer)
{
	switch (renderer)
	{
	case Renderer_D3D9On12:
		return kD3D9On12;
	case Renderer_D3D12:
		return kD3D12;
	default:
		return kD3D9;
	}
}

bool RendererChoice::UsesD3D9On12(Renderer renderer)
{
	return renderer != Renderer_D3D9;
}

bool RendererChoice::PresentsItself(Renderer renderer)
{
	return renderer == Renderer_D3D12;
}
