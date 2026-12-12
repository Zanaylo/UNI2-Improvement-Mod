#include "D3D9/Batch2D/ReplayRule.h"

#include "D3D9/Batch2D/FixedStateTranslation.h"

namespace Batch2D {

namespace {

constexpr uint32_t kScreenQuadFvf = 0x1c4;
constexpr uint32_t kTriangleList = 4;
constexpr uint32_t kScreenQuadStride = 32;
constexpr uint32_t kWorldQuadFvf = 0x1c2;
constexpr uint32_t kWorldQuadStride = 28;

bool IsScreenQuad(const ReplayCandidate& candidate)
{
	return candidate.fvf == kScreenQuadFvf && candidate.stride == kScreenQuadStride;
}

bool IsWorldQuad(const ReplayCandidate& candidate)
{
	return candidate.fvf == kWorldQuadFvf && candidate.stride == kWorldQuadStride;
}

const char* ScopeRefusal(const ReplayCandidate& candidate)
{
	if (candidate.hasEffect && candidate.scope == ReplayScope::Fixed)
		return "it draws through an effect";

	if (!candidate.hasEffect && candidate.scope == ReplayScope::Effects)
		return "it draws without an effect";

	return nullptr;
}

}

const char* RefusalOf(const ReplayCandidate& candidate)
{
	const char* refusal = ScopeRefusal(candidate);
	if (refusal != nullptr)
		return refusal;

	if (!IsScreenQuad(candidate) && !(candidate.hasEffect && IsWorldQuad(candidate)))
		return "its vertices are neither screen quads nor, through an effect, world quads";

	if (candidate.primitive != kTriangleList)
		return "it is not a triangle list";

	if (candidate.blend < kFirstGameBlend || candidate.blend > kLastGameBlend)
		return "its blend leaves the device's state as it was";

	if (candidate.primitives == 0)
		return "it draws nothing";

	return candidate.geometryComplete ? nullptr : "its geometry was not captured whole";
}

ReplayScope ScopeNamed(std::string_view name)
{
	if (name == "effects")
		return ReplayScope::Effects;

	return name == "all" ? ReplayScope::All : ReplayScope::Fixed;
}

bool CaptureMatchesStream(const CapturedGeometry& captured, const StreamCounts& stream)
{
	if (captured.stride == 0 || captured.vertexBytes == 0)
		return false;

	return captured.vertexBytes == stream.vertices * captured.stride && captured.indexCount == stream.indices;
}

}
