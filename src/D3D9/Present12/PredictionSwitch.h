#pragma once

class PredictionSwitch
{
public:
	enum class Action
	{
		None,
		Start,
		Stop,
	};

	static constexpr int kRetryFrames = 300;

	Action Next(bool wanted, bool ready, bool replaying);
	void OnStarted();
	void OnStartFailed();
	bool Owns() const { return m_owns; }

private:
	bool m_owns = false;
	int m_retryIn = 0;
};
