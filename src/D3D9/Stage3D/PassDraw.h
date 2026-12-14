#pragma once

#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectDrawParts.h"
#include "D3D9/Batch2D/RegisterSnapshot.h"
#include "D3D9/Batch2D/ReplayResources.h"
#include "D3D9/Device/StageDetail.h"
#include "D3D9/Stage3D/GeometrySource.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstddef>

namespace Stage3D
{
	struct PassRenderer
	{
		Batch2D::EffectBatchRenderer& renderer;
		Batch2D::ProgramCache& programs;
		Batch2D::RegisterSnapshot& registers;
		IGeometrySource* geometry = nullptr;
	};

	struct PassTarget
	{
		ID3D12Resource* colour;
		ID3D12Resource* extraColours[3] = {};
		UINT colourCount = 1;
		ID3D12Resource* depth;
		const Batch2D::ScreenScale* scale = nullptr;
	};

	bool RecordPassDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, const PassRenderer& renderer,
		Batch2D::ITextureSource& textures, ID3D12GraphicsCommandList* list, const PassTarget& target, char* reason, size_t capacity);
}
