#pragma once

#include "D3D9/Batch2D/EffectProgram.h"
#include "D3D9/Batch2D/FvfLayout.h"
#include "D3D9/Batch2D/ScreenToClip.h"

#include <d3d12.h>

#include <cstdint>

namespace Batch2D
{
	struct ResidentGeometry
	{
		D3D12_VERTEX_BUFFER_VIEW vertices;
		D3D12_INDEX_BUFFER_VIEW indices;
		UINT startIndex;
		INT baseVertex;
	};

	struct EffectDraw
	{
		static constexpr UINT kMostTargets = 4;

		ID3D12Resource* target;
		ID3D12Resource* extraTargets[kMostTargets - 1] = {};
		UINT targetCount = 1;
		ID3D12Resource* depth;
		DXGI_FORMAT depthFormat;
		D3D12_DEPTH_STENCIL_DESC depthState;
		const EffectProgram* program;
		ID3D12Resource* textures[EffectProgram::kMostSlots];
		UINT textureCount = EffectProgram::kMostSlots;
		D3D12_SAMPLER_DESC samplers[EffectProgram::kMostSlots];
		const uint8_t* vertexConstants;
		const uint8_t* pixelConstants;
		D3D12_RENDER_TARGET_BLEND_DESC blend;
		D3D12_CULL_MODE cull;
		bool alphaTest;
		float alphaReference;
		D3D12_VIEWPORT viewport;
		ScreenScale screenScale;
		D3D12_RECT scissor;
		VertexLayout layout;
		const void* vertices;
		uint32_t vertexBytes;
		const void* indices;
		DXGI_FORMAT indexFormat;
		uint32_t indexCount;
		const ResidentGeometry* resident = nullptr;
	};
}
