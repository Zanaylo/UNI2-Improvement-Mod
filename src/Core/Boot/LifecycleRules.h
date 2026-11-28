#pragma once

namespace LifecycleRules
{
	constexpr unsigned long kBootDumpMs = 45000;
	constexpr unsigned long kBootEndMs = 120000;
	constexpr unsigned long kCloseEndMs = 10000;

	enum class Action
	{
		None,
		DumpBootStall,
		EndBootStall,
		EndAfterClose,
	};

	struct State
	{
		unsigned long sinceStartMs;
		bool windowSeen;
		bool bootDumped;
		bool closing;
		unsigned long sinceCloseMs;
	};

	Action Decide(const State& state);
}
