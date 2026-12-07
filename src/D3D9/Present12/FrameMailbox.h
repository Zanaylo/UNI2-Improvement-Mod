#pragma once

#include <Windows.h>

class FrameMailbox
{
public:
	static constexpr int kSlots = 3;
	static constexpr int kNone = -1;

	FrameMailbox();

	int BeginWrite();
	void EndWrite();
	int BeginRead();
	void EndRead();
	void Reset();

	long Published() const;
	long Dropped() const;

private:
	mutable SRWLOCK m_lock;
	int m_writing;
	int m_published;
	int m_reading;
	long m_publishedCount;
	long m_droppedCount;
};
