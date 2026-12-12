#include "D3D9/Present12/PredictionSwitch.h"

PredictionSwitch::Action PredictionSwitch::Next(bool wanted, bool ready, bool replaying)
{
	if (m_owns && !replaying)
		m_owns = false;

	if (!wanted || !ready)
	{
		m_retryIn = 0;

		if (!m_owns)
			return Action::None;

		m_owns = false;
		return Action::Stop;
	}

	if (replaying)
		return Action::None;

	if (m_retryIn > 0)
	{
		--m_retryIn;
		return Action::None;
	}

	return Action::Start;
}

void PredictionSwitch::OnStarted()
{
	m_owns = true;
	m_retryIn = 0;
}

void PredictionSwitch::OnStartFailed()
{
	m_owns = false;
	m_retryIn = kRetryFrames;
}
