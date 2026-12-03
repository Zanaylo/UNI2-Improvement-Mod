#pragma once

#include <cstdint>

namespace MatchConnectSpeed
{
	struct Stats
	{
		bool installed;
		bool fastConnectEnabled;
		bool standbyLagFixEnabled;
		int patchesApplied;
		int patchesTotal;
		long fastSendCount;
		long fastRecvCount;
		long vanillaTrimCount;
		long reliableChunkCount;
		long standbySkipCount;
		uint32_t lastCompressedBytes;
		uint32_t lastRawBytes;
	};

	bool Install();
	void OnFrame();

	void SetFastConnectEnabled(bool enabled);
	void SetStandbyLagFixEnabled(bool enabled);

	Stats GetStats();
}
