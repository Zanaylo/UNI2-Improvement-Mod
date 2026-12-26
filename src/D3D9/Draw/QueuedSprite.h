#pragma once

#include <cstdint>

namespace QueuedSprite
{
	constexpr uint8_t kBlendNormal = 1;
	constexpr uint8_t kFilterLinear = 2;

	struct Corner
	{
		float x;
		float y;
		float z;
		float rhw;
		uint32_t colour;
		uint32_t specular;
		float u;
		float v;
	};

	struct Command
	{
		uint32_t next;
		uint32_t previous;
		uint8_t type;
		uint8_t pad[3];
		Corner corners[4];
		uint32_t texture;
		uint8_t blend;
		uint8_t filter;
	};

	struct Shape
	{
		float x;
		float y;
		float width;
		float height;
		float u0;
		float v0;
		float u1;
		float v1;
		uint32_t left;
		uint32_t right;
	};

	struct Scale
	{
		float x;
		float y;
	};

	inline void Write(Command& out, const Shape& shape, uint32_t texture, const Scale& scale)
	{
		for (int i = 0; i < 4; ++i)
		{
			const bool right = (i & 1) != 0;
			const bool bottom = (i & 2) != 0;

			out.corners[i] = {
				(shape.x + (right ? shape.width : 0.0f)) * scale.x,
				(shape.y + (bottom ? shape.height : 0.0f)) * scale.y,
				0.0f, 1.0f,
				right ? shape.right : shape.left, 0,
				right ? shape.u1 : shape.u0,
				bottom ? shape.v1 : shape.v0,
			};
		}

		out.texture = texture;
		out.blend = kBlendNormal;
		out.filter = kFilterLinear;
	}
}
