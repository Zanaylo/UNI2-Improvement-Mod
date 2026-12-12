#pragma once

#include <cstdint>

class PredictionClock
{
public:
	static constexpr float kLeastAhead = 0.05f;
	static constexpr float kMostAhead = 0.92f;

	explicit PredictionClock(int64_t frequency);

	void OnTickShown(int64_t now);
	float Ahead(int64_t now) const;
	bool Predicts(float ahead) const;
	double PeriodTicks() const { return m_period; }

private:
	int64_t m_frequency;
	double m_period;
	int64_t m_shown = 0;
	bool m_seen = false;
};
