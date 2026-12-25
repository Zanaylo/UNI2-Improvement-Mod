#include "Training/SaveStates/ResetCountdown.h"

bool ResetCountdown::IsReset(uint32_t counter)
{
	const bool wentBack = m_hasCounter && counter < m_lastCounter;
	const bool loaded = m_stateLoaded;

	m_hasCounter = true;
	m_lastCounter = counter;
	m_stateLoaded = false;
	return wentBack && !loaded;
}

bool ResetCountdown::OnTick(const Tick& tick)
{
	if (IsReset(tick.counter))
	{
		m_loadFromReset = tick.loadPending;
		m_waiting = !tick.loadPending;
		m_waitedTicks = 0;
	}

	if (!m_waiting)
		return false;

	if (!tick.roundReady)
	{
		m_waiting = ++m_waitedTicks < kMostWaitTicks;
		return false;
	}

	m_waiting = false;
	return true;
}

void ResetCountdown::OnStateLoaded()
{
	m_stateLoaded = true;
	m_waiting = false;
}

bool ResetCountdown::TakeLoadFromReset()
{
	const bool fromReset = m_loadFromReset;

	m_loadFromReset = false;
	return fromReset;
}

bool ResetCountdown::IsWaiting() const
{
	return m_waiting;
}

void ResetCountdown::Forget()
{
	*this = {};
}
