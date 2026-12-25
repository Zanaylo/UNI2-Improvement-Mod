#pragma once

#include <cstdint>

namespace StandbyRecovery
{
	struct Stats
	{
		bool installed;
		bool enabled;
		long recoveredCount;
		long passThroughCount;
		uint32_t lastDialogId;
	};

	bool Install();
	void SetEnabled(bool enabled);
	Stats GetStats();
}
