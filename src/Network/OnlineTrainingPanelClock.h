#pragma once

#include <cstdint>

class OnlineTrainingPanelClock
{
public:
	bool Advance(int32_t trainingFrame)
	{
		if (trainingFrame == m_lastFrame)
			return false;

		m_lastFrame = trainingFrame;
		return true;
	}

private:
	static constexpr int32_t kNoFrame = -1;

	int32_t m_lastFrame = kNoFrame;
};
