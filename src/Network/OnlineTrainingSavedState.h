#pragma once

#include <cstdint>
#include <cstring>

// The game's state buffer keeps the addresses of the HUD overlay objects, and every battle load recreates them.
// Loading a state of the previous battle wrote through freed memory (crash of 2026-12-25, uni2.exe+0x17e39).
class OnlineTrainingSavedState
{
public:
	static constexpr int kObjects = 3;

	void Saved(const uint32_t (&objects)[kObjects])
	{
		memcpy(m_objects, objects, sizeof(m_objects));
		m_exists = true;
	}

	void Forget()
	{
		m_exists = false;
	}

	bool Exists() const
	{
		return m_exists;
	}

	bool MayLoad(const uint32_t (&objects)[kObjects]) const
	{
		return m_exists && memcmp(m_objects, objects, sizeof(m_objects)) == 0;
	}

private:
	uint32_t m_objects[kObjects] = {};
	bool m_exists = false;
};
