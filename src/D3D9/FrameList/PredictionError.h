#pragma once

#include "D3D9/FrameList/FramePairing.h"

#include <cstdint>

namespace FrameList
{
	class PredictionError : public IMotionSink
	{
	public:
		static constexpr int kBuckets = 6;

		struct KindErrors
		{
			uint32_t count;
			double sum;
			float worst;
			uint32_t buckets[kBuckets];
		};

		explicit PredictionError(float outputScale);

		void OnMotion(const Motion& motion) override;
		void AddError(Kind kind, ScreenPoint predicted, ScreenPoint actual);
		void Merge(const PredictionError& more);
		void Reset();
		const KindErrors& Of(Kind kind) const;

	private:
		float m_outputScale;
		KindErrors m_kinds[Kind_Count] = {};
	};
}
