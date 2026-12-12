#include "D3D9/Present12/ProgramMailbox.h"

int ProgramMailbox::BeginWrite()
{
	AcquireSRWLockExclusive(&m_lock);
	m_writing = kNone;
	for (int slot = 0; slot < kSlots && m_writing == kNone; ++slot)
		m_writing = slot == m_published || slot == m_held ? kNone : slot;

	const int writing = m_writing;
	ReleaseSRWLockExclusive(&m_lock);
	return writing;
}

void ProgramMailbox::EndWrite(uint32_t serial)
{
	AcquireSRWLockExclusive(&m_lock);
	if (m_writing != kNone)
	{
		m_dropped += m_published != kNone ? 1 : 0;
		m_serials[m_writing] = serial;
		m_published = m_writing;
		m_writing = kNone;
	}

	ReleaseSRWLockExclusive(&m_lock);
}

void ProgramMailbox::CancelWrite()
{
	AcquireSRWLockExclusive(&m_lock);
	m_writing = kNone;
	ReleaseSRWLockExclusive(&m_lock);
}

int ProgramMailbox::TakeLatest(uint32_t& serial)
{
	AcquireSRWLockExclusive(&m_lock);
	if (m_published != kNone)
	{
		m_held = m_published;
		m_published = kNone;
	}

	const int held = m_held;
	serial = held != kNone ? m_serials[held] : 0;
	ReleaseSRWLockExclusive(&m_lock);
	return held;
}

void ProgramMailbox::ReleaseHeld()
{
	AcquireSRWLockExclusive(&m_lock);
	m_held = kNone;
	ReleaseSRWLockExclusive(&m_lock);
}

void ProgramMailbox::Reset()
{
	AcquireSRWLockExclusive(&m_lock);
	m_writing = kNone;
	m_published = kNone;
	m_held = kNone;
	m_dropped = 0;
	ReleaseSRWLockExclusive(&m_lock);
}
