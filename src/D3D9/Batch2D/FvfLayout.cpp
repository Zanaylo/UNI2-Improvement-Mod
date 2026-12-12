#include "D3D9/Batch2D/FvfLayout.h"

namespace Batch2D {

namespace {

constexpr uint32_t kPositionMask = 0x00e;
constexpr uint32_t kPosition = 0x002;
constexpr uint32_t kPretransformed = 0x004;
constexpr uint32_t kNormal = 0x010;
constexpr uint32_t kDiffuse = 0x040;
constexpr uint32_t kSpecular = 0x080;
constexpr uint32_t kTextureCountMask = 0xf00;
constexpr uint32_t kTextureCountShift = 8;
constexpr uint32_t kKnownBits = kPositionMask | kNormal | kDiffuse | kSpecular | kTextureCountMask;
constexpr uint32_t kColourBytes = 4;
constexpr uint32_t kThreeFloats = 12;
constexpr uint32_t kTwoFloats = 8;

uint32_t Take(uint32_t& offset, uint32_t bytes)
{
	const uint32_t at = offset;
	offset += bytes;
	return at;
}

}

bool VertexLayoutOf(uint32_t fvf, VertexLayout& layout)
{
	const uint32_t position = fvf & kPositionMask;
	if ((fvf & ~kKnownBits) != 0 || (position != kPosition && position != kPretransformed))
		return false;

	layout.pretransformed = position == kPretransformed;
	layout.positionFormat = layout.pretransformed ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32B32_FLOAT;

	uint32_t offset = layout.pretransformed ? 16 : 12;
	layout.normalOffset = (fvf & kNormal) != 0 ? Take(offset, kThreeFloats) : kAbsent;
	layout.diffuseOffset = (fvf & kDiffuse) != 0 ? Take(offset, kColourBytes) : kAbsent;
	layout.specularOffset = (fvf & kSpecular) != 0 ? Take(offset, kColourBytes) : kAbsent;

	const uint32_t textureSets = (fvf & kTextureCountMask) >> kTextureCountShift;
	layout.uvOffset = textureSets != 0 ? offset : kAbsent;
	layout.stride = offset + textureSets * kTwoFloats;
	return true;
}

}
