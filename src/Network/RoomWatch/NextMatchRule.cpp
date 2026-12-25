#include "Network/RoomWatch/NextMatchRule.h"

NextMatchRule::NextMatchRule(uint32_t windowMs)
	: m_windowMs(windowMs)
{
}

void NextMatchRule::OnWatchStarted()
{
	Cancel();
}

void NextMatchRule::OnMatchOver()
{
	m_matchOver = true;
}

void NextMatchRule::OnUserLeft()
{
	m_userLeft = true;
}

void NextMatchRule::OnWatchEnded(uint32_t now)
{
	m_open = m_matchOver && !m_userLeft;
	m_matchOver = false;
	m_userLeft = false;
	m_endedAt = now;
}

void NextMatchRule::Cancel()
{
	m_open = false;
	m_matchOver = false;
	m_userLeft = false;
}

bool NextMatchRule::MayJoin(uint32_t now)
{
	if (m_open && now - m_endedAt >= m_windowMs)
		m_open = false;

	return m_open;
}
