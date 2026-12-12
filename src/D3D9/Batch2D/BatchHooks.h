#pragma once

#include "D3D9/Batch2D/SpriteBatcher.h"

#include <cstddef>
#include <cstdint>

namespace BatchHooks
{
	struct Geometry
	{
		const uint8_t* vertices;
		uint32_t vertexBytes;
		uint32_t stride;
		const uint16_t* indices;
		uint32_t indexCount;
		bool complete;
	};

	struct Batch
	{
		SpriteBatcher::BatchState state;
		uint32_t primitives;
		Geometry geometry;
	};

	class IObserver
	{
	public:
		virtual ~IObserver() = default;
		virtual void BeforeFlush(const Batch& batch) = 0;
		virtual void AfterFlush(const Batch& batch) = 0;
	};

	bool Install(char* status, size_t capacity);
	bool AddObserver(IObserver* observer, bool wantsGeometry);
	void RemoveObserver(IObserver* observer);
}
