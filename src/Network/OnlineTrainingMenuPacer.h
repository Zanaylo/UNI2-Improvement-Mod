#pragma once

#include "Network/OnlineTrainingMenuView.h"

#include <cstdint>

class OnlineTrainingMenuPacer
{
public:
	static constexpr uint32_t kMinimumMs = 200;
	static constexpr uint32_t kRepeatMs = 1000;

	bool ShouldSend(const OnlineTrainingMenuView::View& view, uint32_t now)
	{
		if (!IsDue(view, now))
			return false;

		m_last = view;
		m_sentMs = now;
		return true;
	}

private:
	bool IsDue(const OnlineTrainingMenuView::View& view, uint32_t now) const
	{
		if (!view.open)
			return m_last.open;

		if (!m_last.open)
			return true;

		return now - m_sentMs >= (OnlineTrainingMenuView::Same(view, m_last) ? kRepeatMs : kMinimumMs);
	}

	OnlineTrainingMenuView::View m_last = {};
	uint32_t m_sentMs = 0;
};
