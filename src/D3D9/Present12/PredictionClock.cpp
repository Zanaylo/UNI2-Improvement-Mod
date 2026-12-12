#include "D3D9/Present12/PredictionClock.h"

namespace {

constexpr double kTicksPerSecond = 60.0;
constexpr double kShortestTick = 0.8;
constexpr double kLongestTick = 1.25;
constexpr double kFollow = 1.0 / 16.0;

}

PredictionClock::PredictionClock(int64_t frequency)
	: m_frequency(frequency), m_period(static_cast<double>(frequency) / kTicksPerSecond)
{
}

void PredictionClock::OnTickShown(int64_t now)
{
	if (m_seen)
	{
		const double nominal = static_cast<double>(m_frequency) / kTicksPerSecond;
		double interval = static_cast<double>(now - m_shown);
		interval = interval < nominal * kShortestTick ? nominal * kShortestTick : interval;
		interval = interval > nominal * kLongestTick ? nominal * kLongestTick : interval;
		m_period += (interval - m_period) * kFollow;
	}

	m_shown = now;
	m_seen = true;
}

float PredictionClock::Ahead(int64_t now) const
{
	if (!m_seen)
		return -1.0f;

	return static_cast<float>(static_cast<double>(now - m_shown) / m_period);
}

bool PredictionClock::Predicts(float ahead) const
{
	return ahead >= kLeastAhead && ahead < kMostAhead;
}
