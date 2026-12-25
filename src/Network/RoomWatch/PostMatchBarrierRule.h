#pragma once

#include <cstdint>

class PostMatchBarrierRule
{
public:
	enum class Step
	{
		None,
		PassBarrier1,
		PassBarrier2,
		LeaveCleanup,
		EnterIdle,
		ReloadRoomScreen,
	};

	explicit PostMatchBarrierRule(uint32_t graceMs);

	void Arm();
	void Disarm();
	bool IsArmed() const;

	Step Update(int task, bool roomScreenIsLight, uint32_t now);
	void Reset();

private:
	uint32_t m_graceMs;
	int m_task = 0;
	uint32_t m_seenAt = 0;
	bool m_armed = false;
	bool m_steppedIn = false;
};
