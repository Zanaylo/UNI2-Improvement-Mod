#include "Core/Boot/LifecycleRules.h"

LifecycleRules::Action LifecycleRules::Decide(const State& state)
{
	if (state.closing)
		return state.sinceCloseMs >= kCloseEndMs ? Action::EndAfterClose : Action::None;

	if (state.windowSeen || state.sinceStartMs < kBootDumpMs)
		return Action::None;

	if (!state.bootDumped)
		return Action::DumpBootStall;

	return state.sinceStartMs >= kBootEndMs ? Action::EndBootStall : Action::None;
}
