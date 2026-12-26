#pragma once

#include "Network/OnlineTrainingProtocol.h"

class OnlineTrainingCommandQueue
{
public:
	using Command = OnlineTrainingProtocol::Command;

	static constexpr int kCapacity = 4;

	void Clear()
	{
		m_count = 0;
	}

	void Push(Command command)
	{
		if (command == Command::None || m_count == kCapacity || Holds(command))
			return;

		m_commands[m_count++] = command;
	}

	Command Pop()
	{
		if (m_count == 0)
			return Command::None;

		const Command first = m_commands[0];
		--m_count;

		for (int i = 0; i < m_count; ++i)
			m_commands[i] = m_commands[i + 1];

		return first;
	}

	bool IsEmpty() const
	{
		return m_count == 0;
	}

	bool HasApplyConfig() const
	{
		for (int i = 0; i < m_count; ++i)
		{
			if (OnlineTrainingProtocol::IsApplyConfigCommand(m_commands[i]))
				return true;
		}

		return false;
	}

private:
	bool Holds(Command command) const
	{
		for (int i = 0; i < m_count; ++i)
		{
			if (m_commands[i] == command)
				return true;
		}

		return false;
	}

	Command m_commands[kCapacity] = {};
	int m_count = 0;
};
