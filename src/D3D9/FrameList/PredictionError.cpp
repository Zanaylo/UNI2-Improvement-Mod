#include "D3D9/FrameList/PredictionError.h"

#include <cmath>

namespace FrameList {

namespace {

constexpr float kBucketLimits[PredictionError::kBuckets - 1] = { 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };

int BucketOf(float error)
{
	int bucket = 0;
	while (bucket < PredictionError::kBuckets - 1 && error >= kBucketLimits[bucket])
		++bucket;

	return bucket;
}

float Extrapolated(float before, float now)
{
	return now + (now - before);
}

}

PredictionError::PredictionError(float outputScale)
	: m_outputScale(outputScale)
{
}

void PredictionError::OnMotion(const Motion& motion)
{
	const ScreenPoint predicted = { Extrapolated(motion.before.x, motion.now.x), Extrapolated(motion.before.y, motion.now.y) };
	AddError(motion.kind, predicted, motion.next);
}

void PredictionError::AddError(Kind which, ScreenPoint predicted, ScreenPoint actual)
{
	const float dx = predicted.x - actual.x;
	const float dy = predicted.y - actual.y;
	const float error = std::sqrt(dx * dx + dy * dy) * m_outputScale;

	KindErrors& kind = m_kinds[which];
	++kind.count;
	kind.sum += error;
	kind.worst = error > kind.worst ? error : kind.worst;
	++kind.buckets[BucketOf(error)];
}

void PredictionError::Merge(const PredictionError& more)
{
	for (int index = 0; index < Kind_Count; ++index)
	{
		KindErrors& into = m_kinds[index];
		const KindErrors& from = more.m_kinds[index];
		into.count += from.count;
		into.sum += from.sum;
		into.worst = from.worst > into.worst ? from.worst : into.worst;
		for (int bucket = 0; bucket < kBuckets; ++bucket)
			into.buckets[bucket] += from.buckets[bucket];
	}
}

void PredictionError::Reset()
{
	for (KindErrors& kind : m_kinds)
		kind = KindErrors();
}

const PredictionError::KindErrors& PredictionError::Of(Kind kind) const
{
	return m_kinds[kind];
}

}
