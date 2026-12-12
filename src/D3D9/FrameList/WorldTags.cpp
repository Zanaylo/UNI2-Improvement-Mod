#include "D3D9/FrameList/WorldTags.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace FrameList {

namespace {

constexpr int kTranslation = 12;
constexpr WorldStep kStill = { 0.0f, 0.0f, 0.0f };
constexpr float kMaxObjectStepSq = 1.0f;
constexpr float kMaxViewStep = 0.5f;
constexpr float kOrientationEpsilon = 1e-4f;

bool SameOrientation(const float* a, const float* b)
{
	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
		{
			if (std::fabs(a[row * 4 + col] - b[row * 4 + col]) > kOrientationEpsilon)
				return false;
		}
	}

	return true;
}

void Transpose(const float* in, float* out)
{
	for (int row = 0; row < 4; ++row)
	{
		for (int column = 0; column < 4; ++column)
			out[column * 4 + row] = in[row * 4 + column];
	}
}

float DistanceSquared(const float* a, const float* b)
{
	const float x = a[0] - b[0];
	const float y = a[1] - b[1];
	const float z = a[2] - b[2];
	return x * x + y * y + z * z;
}

WorldStep Difference(const float* now, const float* before)
{
	return { now[0] - before[0], now[1] - before[1], now[2] - before[2] };
}

bool IsFighter(const float* position, const FighterStep& fighter, bool shadow)
{
	if (!fighter.present || std::fabs(position[0] - fighter.positionX) > WorldTags::kPixelX)
		return false;

	return shadow || std::fabs(position[1] - fighter.positionY) <= WorldTags::kPixelY;
}

}

void WorldTags::Add(const float* pushed, const float* objectWorld, uint64_t key, int side, bool shadow)
{
	Tick& open = Open();
	if (open.count >= kMostTags)
	{
		++m_dropped;
		return;
	}

	Tag& tag = open.tags[open.count++];
	memcpy(tag.pushed, pushed, sizeof(tag.pushed));
	memcpy(tag.position, objectWorld + kTranslation, sizeof(tag.position));
	tag.key = key;
	tag.side = side;
	tag.shadow = shadow;
	tag.step = kStill;
}

void WorldTags::NoteView(const float* view)
{
	Tick& open = Open();
	if (!open.hasView)
	{
		memcpy(open.view, view, sizeof(open.view));
		open.hasView = true;
		open.viewCount = 1;
		return;
	}

	if (memcmp(open.view, view, sizeof(open.view)) != 0)
		++open.viewCount;
}

void WorldTags::Close(const FighterStep (&fighters)[kSides])
{
	TickMotion motion = {};
	motion.fighters[0] = fighters[0];
	motion.fighters[1] = fighters[1];
	Close(motion);
}

void WorldTags::Close(const TickMotion& motion)
{
	Tick& closed = Open();
	const Tick& previous = Closed();
	closed.freezeCamera = motion.freezeCamera;
	m_open = (m_open + 1) % kTicks;
	Open().count = 0;
	Open().hasView = false;
	Open().viewCount = 0;
	Open().freezeCamera = false;

	for (int index = 0; index < closed.count; ++index)
	{
		Tag& tag = closed.tags[index];
		const bool sided = tag.side >= 0 && tag.side < kSides;
		if (sided && IsFighter(tag.position, motion.fighters[tag.side], tag.shadow))
		{
			if (motion.freezeSide[tag.side])
			{
				tag.step = kStill;
				continue;
			}

			const FighterStep& fighter = motion.fighters[tag.side];
			tag.step = { fighter.stepX, tag.shadow ? 0.0f : fighter.stepY, 0.0f };
			continue;
		}

		if (motion.freezeAll || (sided && motion.freezeSide[tag.side]))
		{
			tag.step = kStill;
			continue;
		}

		const Tag* nearest = nullptr;
		float best = FLT_MAX;
		for (int before = 0; before < previous.count; ++before)
		{
			const Tag& candidate = previous.tags[before];
			const float distance = candidate.key == tag.key ? DistanceSquared(candidate.position, tag.position) : FLT_MAX;
			if (distance < best)
			{
				best = distance;
				nearest = &candidate;
			}
		}

		tag.step = (nearest != nullptr && best <= kMaxObjectStepSq) ? Difference(tag.position, nearest->position) : kStill;
	}
}

bool WorldTags::StepOfWorld(const float* transposed, WorldStep& step) const
{
	float pushed[kMatrixFloats] = {};
	Transpose(transposed, pushed);
	const Tick& closed = Closed();
	for (int index = 0; index < closed.count; ++index)
	{
		if (memcmp(closed.tags[index].pushed, pushed, sizeof(pushed)) != 0)
			continue;

		step = closed.tags[index].step;
		return true;
	}

	return false;
}

bool WorldTags::StepOfView(const float* transposed, WorldStep& step) const
{
	float view[kMatrixFloats] = {};
	Transpose(transposed, view);
	const Tick& closed = Closed();
	const Tick& previous = Previous();
	if (!closed.hasView || memcmp(closed.view, view, sizeof(view)) != 0)
		return false;

	if (!previous.hasView || closed.freezeCamera || !SameOrientation(closed.view, previous.view))
	{
		step = kStill;
		return true;
	}

	const WorldStep diff = Difference(closed.view + kTranslation, previous.view + kTranslation);
	if (std::fabs(diff.x) > kMaxViewStep || std::fabs(diff.y) > kMaxViewStep || std::fabs(diff.z) > kMaxViewStep)
	{
		step = kStill;
		return true;
	}

	step = diff;
	return true;
}

void WorldTags::Reset()
{
	for (Tick& tick : m_ticks)
	{
		tick.count = 0;
		tick.hasView = false;
		tick.viewCount = 0;
		tick.freezeCamera = false;
	}

	m_dropped = 0;
}

}
