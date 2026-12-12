#include "D3D9/FrameReplay/RecordCost.h"

namespace FrameReplay {

namespace {

constexpr double kMillisecondsPerSecond = 1000.0;

double Milliseconds(uint64_t ticks, uint64_t frequency)
{
	return frequency != 0 ? static_cast<double>(ticks) * kMillisecondsPerSecond / static_cast<double>(frequency) : 0.0;
}

double Larger(double a, double b)
{
	return a > b ? a : b;
}

}

double PairedMilliseconds(const uint64_t* stamps, uint32_t count, uint64_t frequency)
{
	uint64_t ticks = 0;
	for (uint32_t index = 1; index < count; index += 2)
		ticks += stamps[index] - stamps[index - 1];

	return Milliseconds(ticks, frequency);
}

double SpanMilliseconds(const uint64_t* stamps, uint32_t count, uint64_t frequency)
{
	if (count < 2)
		return 0.0;

	return Milliseconds(stamps[count - 1] - stamps[0], frequency);
}

double CpuMilliseconds(const TickCost& cost)
{
	double total = 0.0;
	for (double phase : cost.cpu)
		total += phase;

	return total;
}

void CostTotals::Add(const TickCost& cost)
{
	for (int phase = 0; phase < Batch2D::kRecordPhases; ++phase)
	{
		m_sum.cpu[phase] += cost.cpu[phase];
		m_worst.cpu[phase] = Larger(m_worst.cpu[phase], cost.cpu[phase]);
	}

	m_sum.gpuDraws += cost.gpuDraws;
	m_sum.gpuSpan += cost.gpuSpan;
	m_sum.draws += cost.draws;
	m_worst.gpuDraws = Larger(m_worst.gpuDraws, cost.gpuDraws);
	m_worst.gpuSpan = Larger(m_worst.gpuSpan, cost.gpuSpan);
	m_worst.draws = cost.draws > m_worst.draws ? cost.draws : m_worst.draws;
	++m_ticks;
}

TickCost CostTotals::Mean() const
{
	if (m_ticks == 0)
		return {};

	TickCost mean = {};
	for (int phase = 0; phase < Batch2D::kRecordPhases; ++phase)
		mean.cpu[phase] = m_sum.cpu[phase] / m_ticks;

	mean.gpuDraws = m_sum.gpuDraws / m_ticks;
	mean.gpuSpan = m_sum.gpuSpan / m_ticks;
	mean.draws = m_sum.draws / m_ticks;
	return mean;
}

}
