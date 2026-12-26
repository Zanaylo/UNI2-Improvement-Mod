#pragma once

class DrawLease
{
public:
	// The game can draw a few times per Present while it catches up; ending sooner makes the picture flicker.
	static constexpr int kDraws = 8;

	void Renew() { m_left = kDraws; }
	void End() { m_left = 0; }

	bool Use()
	{
		if (m_left == 0)
			return false;

		--m_left;
		return true;
	}

private:
	int m_left = 0;
};
