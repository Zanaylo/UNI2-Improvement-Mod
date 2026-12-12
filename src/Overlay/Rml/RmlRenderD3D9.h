#pragma once

#include "D3D9/Overlay12/OverlayTypes.h"

#include <RmlUi/Core/RenderInterface.h>

#include <d3d12.h>
#include <d3d9.h>

#include <cstdint>
#include <vector>

class RmlRenderD3D9 final : public Rml::RenderInterface
{
public:
	bool BeginFrame(IDirect3DDevice9* device, int width, int height);
	void EndFrame();

	Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
		Rml::Span<const int> indices) override;
	void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
		Rml::TextureHandle texture) override;
	void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

	Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
	Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
	void ReleaseTexture(Rml::TextureHandle texture) override;

	void EnableScissorRegion(bool enable) override;
	void SetScissorRegion(Rml::Rectanglei region) override;
	void SetTransform(const Rml::Matrix4f* transform) override;

private:
	struct Vertex
	{
		float x;
		float y;
		float z;
		uint32_t colour;
		float u;
		float v;
	};

	struct Geometry
	{
		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;
	};

	void SetupState(int width, int height);
	Rml::TextureHandle Upload(const uint8_t* bgraPremultiplied, int width, int height);

	IDirect3DDevice9* m_device = nullptr;
	IDirect3DStateBlock9* m_saved = nullptr;
	D3DMATRIX m_savedWorld = {};
	D3DMATRIX m_savedView = {};
	D3DMATRIX m_savedProjection = {};
	float m_transform[16] = {};
	bool m_hasTransform = false;
	bool m_recording12 = false;
	float m_ortho12[16] = {};
	bool m_scissorEnabled = false;
	D3D12_RECT m_scissorRect = {};
	std::vector<Overlay12::OverlayVertex> m_scratch12;
};
