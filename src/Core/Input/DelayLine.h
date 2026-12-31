#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>

template <typename State, int Capacity>
class DelayLine
{
	static_assert(std::is_trivially_copyable<State>::value, "states are compared and copied as bytes");

public:
	void Push(int64_t time, const State& state)
	{
		if (m_count > 0 && memcmp(&Entry(m_count - 1).state, &state, sizeof(State)) == 0)
			return;

		if (m_count == Capacity)
		{
			m_first = (m_first + 1) % Capacity;
			--m_count;
		}

		Entry(m_count) = { time, state };
		++m_count;
	}

	bool At(int64_t time, State& out) const
	{
		if (m_count == 0)
			return false;

		int index = m_count - 1;

		while (index > 0 && Entry(index).time > time)
			--index;

		out = Entry(index).state;
		return true;
	}

	void Clear()
	{
		m_first = 0;
		m_count = 0;
	}

private:
	struct Change
	{
		int64_t time;
		State state;
	};

	Change& Entry(int index)
	{
		return m_changes[(m_first + index) % Capacity];
	}

	const Change& Entry(int index) const
	{
		return m_changes[(m_first + index) % Capacity];
	}

	Change m_changes[Capacity] = {};
	int m_first = 0;
	int m_count = 0;
};
