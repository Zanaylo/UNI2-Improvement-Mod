#pragma once

#include <cstdint>

class ResetCountdown
{
public:
	static constexpr int kMostWaitTicks = 300;

	struct Tick
	{
		uint32_t counter;
		bool roundReady;
		bool loadPending;
	};

	bool OnTick(const Tick& tick);
	void OnStateLoaded();
	bool TakeLoadFromReset();
	bool IsWaiting() const;
	void Forget();

private:
	bool IsReset(uint32_t counter);

	bool m_hasCounter = false;
	bool m_stateLoaded = false;
	bool m_loadFromReset = false;
	bool m_waiting = false;
	int m_waitedTicks = 0;
	uint32_t m_lastCounter = 0;
};
