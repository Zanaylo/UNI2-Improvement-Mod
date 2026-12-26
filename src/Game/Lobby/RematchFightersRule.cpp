#include "Game/Lobby/RematchFightersRule.h"

RematchFightersRule::Verdict RematchFightersRule::Loaded::Judge(const Fighters& next, bool everyoneReloads) const
{
	if (!m_forgotten && (!m_known || next == m_fighters))
		return Verdict::Keep;

	return everyoneReloads ? Verdict::Reload : Verdict::OutOfDate;
}

void RematchFightersRule::Loaded::Remember(const Fighters& fighters)
{
	m_fighters = fighters;
	m_known = true;
	m_forgotten = false;
}

void RematchFightersRule::Loaded::Forget()
{
	m_forgotten = true;
}

bool RematchFightersRule::Loaded::IsForgotten() const
{
	return m_forgotten;
}
