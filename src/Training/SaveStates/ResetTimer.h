#pragma once

namespace ResetTimer
{
	void BeforeTick();
	bool IsWaiting();

	bool TakeLoadFromReset();
	void OnStateLoaded();

	void Forget();
}
