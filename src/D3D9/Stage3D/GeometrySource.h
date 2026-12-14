#pragma once

#include "D3D9/Batch2D/EffectDraw.h"
#include "D3D9/Device/StageDetail.h"

#include <d3d9.h>

#include <cstdint>

namespace Stage3D
{
	class IGeometrySource
	{
	public:
		virtual ~IGeometrySource() = default;
		virtual bool Resolve(IDirect3DDevice9* device, const StageDetail::IndexedDraw& call, uint32_t stride,
			Batch2D::ResidentGeometry& geometry) = 0;
	};
}
