#pragma once

#include "D3D9/Batch2D/RecordClock.h"

#include <cstdint>

namespace FrameReplay
{
	struct TickCost
	{
		double cpu[Batch2D::kRecordPhases];
		double gpuDraws;
		double gpuSpan;
		int draws;
	};

	double PairedMilliseconds(const uint64_t* stamps, uint32_t count, uint64_t frequency);
	double SpanMilliseconds(const uint64_t* stamps, uint32_t count, uint64_t frequency);
	double CpuMilliseconds(const TickCost& cost);

	class CostTotals
	{
	public:
		void Add(const TickCost& cost);
		TickCost Mean() const;
		const TickCost& Worst() const { return m_worst; }
		int Ticks() const { return m_ticks; }

	private:
		TickCost m_sum = {};
		TickCost m_worst = {};
		int m_ticks = 0;
	};
}
