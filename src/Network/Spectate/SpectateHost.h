#pragma once

#include "Network/NetLink.h"

#include <cstdint>
#include <vector>

namespace SpectateHost
{
	constexpr int kMostViewers = 24;

	enum ViewerState
	{
		Viewer_Pending,
		Viewer_Accepted,
		Viewer_Kicked
	};

	struct Viewer
	{
		uint64_t id;
		ViewerState state;
		uint32_t armedAt;
		bool prepared;
		bool watching;
		int sentThrough;
		int ackedFrame;
		uint32_t rewoundAt;
		bool catchingUp;
	};

	void Initialize();
	void Update();
	void Tick(const NetLink::Snapshot& snapshot);

	void Receive(uint8_t type, const uint8_t* data, int size, uint64_t from);

	bool IsAllowed();
	void SetAllowed(bool allowed);

	uint64_t UploadedBytes();

	int MaxViewers();
	void SetMaxViewers(int count);

	const char* Code();

	void Snapshot(std::vector<Viewer>& out);
	int WatchingCount();

	void Approve(uint64_t id);
	void Kick(uint64_t id);
	void Forget(uint64_t id);

	const char* StatusText();
}
