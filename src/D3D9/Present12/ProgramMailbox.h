#pragma once

#include <Windows.h>

#include <cstdint>

class ProgramMailbox
{
public:
	static constexpr int kSlots = 3;
	static constexpr int kNone = -1;

	int BeginWrite();
	void EndWrite(uint32_t serial);
	void CancelWrite();
	int TakeLatest(uint32_t& serial);
	void ReleaseHeld();
	void Reset();
	long Dropped() const
	{
		AcquireSRWLockShared(const_cast<SRWLOCK*>(&m_lock));
		const long dropped = m_dropped;
		ReleaseSRWLockShared(const_cast<SRWLOCK*>(&m_lock));
		return dropped;
	}

private:
	SRWLOCK m_lock = SRWLOCK_INIT;
	int m_writing = kNone;
	int m_published = kNone;
	int m_held = kNone;
	uint32_t m_serials[kSlots] = {};
	long m_dropped = 0;
};
