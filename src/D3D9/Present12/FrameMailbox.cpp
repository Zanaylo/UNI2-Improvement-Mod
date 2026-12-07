#include "D3D9/Present12/FrameMailbox.h"

FrameMailbox::FrameMailbox()
	: m_lock(SRWLOCK_INIT)
	, m_writing(kNone)
	, m_published(kNone)
	, m_reading(kNone)
	, m_publishedCount(0)
	, m_droppedCount(0)
{
}

int FrameMailbox::BeginWrite()
{
	AcquireSRWLockExclusive(&m_lock);

	m_writing = kNone;

	for (int slot = 0; slot < kSlots; ++slot)
	{
		if (slot == m_published || slot == m_reading)
			continue;

		m_writing = slot;
		break;
	}

	const int writing = m_writing;
	ReleaseSRWLockExclusive(&m_lock);
	return writing;
}

void FrameMailbox::EndWrite()
{
	AcquireSRWLockExclusive(&m_lock);

	if (m_writing != kNone)
	{
		if (m_published != kNone)
			++m_droppedCount;

		m_published = m_writing;
		m_writing = kNone;
		++m_publishedCount;
	}

	ReleaseSRWLockExclusive(&m_lock);
}

int FrameMailbox::BeginRead()
{
	AcquireSRWLockExclusive(&m_lock);

	m_reading = m_published;
	m_published = kNone;

	const int reading = m_reading;
	ReleaseSRWLockExclusive(&m_lock);
	return reading;
}

void FrameMailbox::EndRead()
{
	AcquireSRWLockExclusive(&m_lock);
	m_reading = kNone;
	ReleaseSRWLockExclusive(&m_lock);
}

void FrameMailbox::Reset()
{
	AcquireSRWLockExclusive(&m_lock);
	m_writing = kNone;
	m_published = kNone;
	m_reading = kNone;
	m_publishedCount = 0;
	m_droppedCount = 0;
	ReleaseSRWLockExclusive(&m_lock);
}

long FrameMailbox::Published() const
{
	AcquireSRWLockShared(&m_lock);
	const long count = m_publishedCount;
	ReleaseSRWLockShared(&m_lock);
	return count;
}

long FrameMailbox::Dropped() const
{
	AcquireSRWLockShared(&m_lock);
	const long count = m_droppedCount;
	ReleaseSRWLockShared(&m_lock);
	return count;
}
