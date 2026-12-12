#pragma once

#include "D3D9/Batch2D/BatchHooks.h"
#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectDrawParts.h"
#include "D3D9/Batch2D/FixedBatchRenderer.h"
#include "D3D9/Batch2D/RegisterSnapshot.h"
#include "D3D9/Batch2D/ReplayResources.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Batch2D
{
	struct CapturedBatch
	{
		SpriteBatcher::BatchState state;
		IDirect3DBaseTexture9* texture;
		std::vector<uint8_t> vertices;
		std::vector<uint16_t> indices;
		uint32_t stride;
		D3D12_RECT scissor;
		D3DVIEWPORT9 viewport;
		ScreenScale screenScale;
		bool magnifyLinear;
		DWORD cull;
		bool alphaTest;
		DWORD alphaReference;
		D3D12_DEPTH_STENCIL_DESC depthState;
		const void* effect;
		const void* technique;
		uint32_t passIndex = 0;
		char techniqueName[48];
	};

	struct BatchRenderers
	{
		FixedBatchRenderer& fixed;
		EffectBatchRenderer& effect;
		ProgramCache& programs;
	};

	struct BatchTarget
	{
		ID3D12Resource* colour;
		ID3D12Resource* extraColours[3] = {};
		UINT colourCount = 1;
		ID3D12Resource* depth;
		DXGI_FORMAT depthFormat;
	};

	ReplayCandidate CandidateOf(const BatchHooks::Batch& batch, ReplayScope scope);
	void CaptureBatch(IDirect3DDevice9* device, const BatchHooks::Batch& batch, CapturedBatch& captured);
	void ReleaseBatch(CapturedBatch& captured);
	bool RecordBatch(const BatchRenderers& renderers, ID3D12GraphicsCommandList* list, const BatchTarget& target,
		ITextureSource& textures, const RegisterSnapshot& registers, const CapturedBatch& captured, char* reason, size_t capacity);
}
