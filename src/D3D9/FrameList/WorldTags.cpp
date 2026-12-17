#include "D3D9/FrameList/WorldTags.h"

#include <algorithm>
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
constexpr uint32_t kHashSeed = 2166136261u;
constexpr uint32_t kHashPrime = 16777619u;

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

WorldTags::WorldTags()
{
	Reset();
}

void WorldTags::Clear(Tick& tick)
{
	tick.count = 0;
	tick.objectCount = 0;
	tick.hasView = false;
	tick.viewCount = 0;
	tick.freezeCamera = false;
	std::fill(tick.buckets, tick.buckets + kBuckets, kNone);
}

int WorldTags::BucketOf(const float* pushed)
{
	uint32_t words[kMatrixFloats] = {};
	memcpy(words, pushed, sizeof(words));

	uint32_t hash = kHashSeed;
	for (const uint32_t word : words)
		hash = (hash ^ word ^ (word >> 16)) * kHashPrime;

	return static_cast<int>((hash ^ (hash >> 16)) % kBuckets);
}

const WorldTags::Tag* WorldTags::FindPushed(const Tick& tick, const float* pushed, int bucket)
{
	for (int16_t index = tick.buckets[bucket]; index != kNone; index = tick.tags[index].nextInBucket)
	{
		if (memcmp(tick.tags[index].pushed, pushed, sizeof(Tag::pushed)) == 0)
			return &tick.tags[index];
	}

	return nullptr;
}

bool WorldTags::IsSameObject(const Tag& a, const Tag& b)
{
	return a.key == b.key && a.side == b.side && a.shadow == b.shadow &&
		memcmp(a.position, b.position, sizeof(a.position)) == 0;
}

void WorldTags::SortObjects(Tick& tick)
{
	for (int index = 0; index < tick.count; ++index)
	{
		const bool repeated = index > 0 && IsSameObject(tick.tags[index - 1], tick.tags[index]);
		if (!repeated && std::isfinite(tick.tags[index].position[0]))
			tick.objects[tick.objectCount++] = static_cast<int16_t>(index);
	}

	const Tag* const tags = tick.tags;
	std::sort(tick.objects, tick.objects + tick.objectCount, [tags](int16_t a, int16_t b) {
		if (tags[a].key != tags[b].key)
			return tags[a].key < tags[b].key;

		return tags[a].position[0] != tags[b].position[0] ? tags[a].position[0] < tags[b].position[0] : a < b;
	});
}

const WorldTags::Tag* WorldTags::Nearest(const Tick& tick, const Tag& tag)
{
	const Tag* const tags = tick.tags;
	const int16_t* const first = tick.objects;
	const int16_t* const last = first + tick.objectCount;
	const int16_t* const start = std::lower_bound(first, last, tag, [tags](int16_t index, const Tag& wanted) {
		return tags[index].key != wanted.key ? tags[index].key < wanted.key : tags[index].position[0] < wanted.position[0];
	});

	const Tag* nearest = nullptr;
	float best = FLT_MAX;
	const auto canImprove = [&](const Tag& candidate) {
		const float across = candidate.position[0] - tag.position[0];
		return candidate.key == tag.key && across * across < best;
	};
	const auto consider = [&](const Tag& candidate) {
		const float distance = DistanceSquared(candidate.position, tag.position);
		if (distance >= best)
			return;

		best = distance;
		nearest = &candidate;
	};

	for (const int16_t* right = start; right != last && canImprove(tags[*right]); ++right)
		consider(tags[*right]);

	for (const int16_t* left = start; left != first && canImprove(tags[left[-1]]); --left)
		consider(tags[left[-1]]);

	return best <= kMaxObjectStepSq ? nearest : nullptr;
}

WorldStep WorldTags::StepOf(const Tag& tag, const Tick& previous, const TickMotion& motion)
{
	const bool sided = tag.side >= 0 && tag.side < kSides;
	if (sided && motion.freezeSide[tag.side])
		return kStill;

	if (sided && IsFighter(tag.position, motion.fighters[tag.side], tag.shadow))
	{
		const FighterStep& fighter = motion.fighters[tag.side];
		return { fighter.stepX, tag.shadow ? 0.0f : fighter.stepY, 0.0f };
	}

	if (motion.freezeAll)
		return kStill;

	const Tag* const nearest = Nearest(previous, tag);
	return nearest != nullptr ? Difference(tag.position, nearest->position) : kStill;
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
	tag.nextInBucket = kNone;

	const int bucket = BucketOf(pushed);
	if (FindPushed(open, pushed, bucket) != nullptr)
		return;

	tag.nextInBucket = open.buckets[bucket];
	open.buckets[bucket] = static_cast<int16_t>(open.count - 1);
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
	Clear(Open());

	for (int index = 0; index < closed.count; ++index)
	{
		Tag& tag = closed.tags[index];
		const bool repeated = index > 0 && IsSameObject(closed.tags[index - 1], tag);
		tag.step = repeated ? closed.tags[index - 1].step : StepOf(tag, previous, motion);
	}

	SortObjects(closed);
}

bool WorldTags::StepOfWorld(const float* transposed, WorldStep& step) const
{
	float pushed[kMatrixFloats] = {};
	Transpose(transposed, pushed);
	const Tag* const tag = FindPushed(Closed(), pushed, BucketOf(pushed));
	if (tag == nullptr)
		return false;

	step = tag->step;
	return true;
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
		Clear(tick);

	m_dropped = 0;
}

}
