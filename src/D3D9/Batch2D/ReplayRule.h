#pragma once

#include <cstdint>
#include <string_view>

namespace Batch2D
{
	enum class ReplayScope : unsigned char
	{
		Fixed,
		Effects,
		All,
	};

	struct ReplayCandidate
	{
		uint32_t fvf;
		uint32_t primitive;
		uint32_t stride;
		uint32_t primitives;
		uint8_t blend;
		bool hasEffect;
		bool geometryComplete;
		ReplayScope scope;
	};

	struct CapturedGeometry
	{
		uint32_t vertexBytes;
		uint32_t stride;
		uint32_t indexCount;
	};

	struct StreamCounts
	{
		uint32_t vertices;
		uint32_t indices;
	};

	const char* RefusalOf(const ReplayCandidate& candidate);
	ReplayScope ScopeNamed(std::string_view name);
	bool CaptureMatchesStream(const CapturedGeometry& captured, const StreamCounts& stream);
}
