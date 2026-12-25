#pragma once

#include <cstdint>

class NextMatchRule
{
public:
	explicit NextMatchRule(uint32_t windowMs);

	void OnWatchStarted();
	void OnMatchOver();
	void OnUserLeft();
	void OnWatchEnded(uint32_t now);
	void Cancel();
	bool MayJoin(uint32_t now);

private:
	uint32_t m_windowMs;
	uint32_t m_endedAt = 0;
	bool m_matchOver = false;
	bool m_userLeft = false;
	bool m_open = false;
};
