#include "Training/SaveStates/LoadStateCountdown.h"

int LoadStateCountdown::OnStateLoaded(bool enabled, int frames, int slot)
{
	if (m_reloading)
	{
		m_reloading = false;
		return 0;
	}

	m_loadedSlot = slot;
	return enabled ? frames : 0;
}

bool LoadStateCountdown::BeginReload(int selectedSlot)
{
	if (m_loadedSlot == kNoSlot || selectedSlot != m_loadedSlot)
		return false;

	m_reloading = true;
	return true;
}

void LoadStateCountdown::Forget()
{
	m_loadedSlot = kNoSlot;
	m_reloading = false;
}
