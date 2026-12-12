#pragma once

#include <d3d12.h>

#include <cstdint>
#include <vector>

namespace Overlay12
{
	struct OverlayVertex
	{
		float x;
		float y;
		float u;
		float v;
		uint32_t bgra;
	};

	enum class OverlayBlend : uint8_t
	{
		Normal = 0,
		Additive = 1,
		Subtractive = 2,
		Premultiplied = 3,
		ImGui = 4,
		Count = 5,
	};

	struct OverlayDraw
	{
		uint64_t textureId;
		int32_t baseVertex;
		uint32_t firstIndex;
		uint32_t count;
		D3D12_RECT scissor;
		float transform[16];
		OverlayBlend blend;
		bool indexed;
		bool hasScissor;
	};

	struct OverlaySnapshot
	{
		std::vector<OverlayVertex> vertices;
		std::vector<uint32_t> indices;
		std::vector<OverlayDraw> draws;
		uint32_t width = 0;
		uint32_t height = 0;

		void Clear()
		{
			vertices.clear();
			indices.clear();
			draws.clear();
			width = 0;
			height = 0;
		}
	};

	struct TextureUploadData
	{
		uint64_t id = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		uint32_t rowBytes = 0;
		uint32_t rows = 0;
		std::vector<uint8_t> pixels;
	};

	struct TextureSubUpload
	{
		uint64_t id = 0;
		uint32_t x = 0;
		uint32_t y = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t rowBytes = 0;
		std::vector<uint8_t> pixels;
	};

	inline bool IsNativeTexture(uint64_t id)
	{
		return (id & 1u) != 0;
	}

	inline uint32_t RgbaToBgra(uint32_t rgba)
	{
		return (rgba & 0xFF00FF00u) | ((rgba & 0x00FF0000u) >> 16) | ((rgba & 0x000000FFu) << 16);
	}

	void MakeOrtho(float left, float right, float top, float bottom, float out[16]);
	void MultiplyMatrix(const float left[16], const float right[16], float out[16]);
	D3D12_RECT ClampScissor(float left, float top, float right, float bottom, uint32_t width, uint32_t height);
}
