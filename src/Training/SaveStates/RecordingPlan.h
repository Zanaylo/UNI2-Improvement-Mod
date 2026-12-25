#pragma once

#include <cstdint>

namespace RecordingPlan
{
	struct Take
	{
		int32_t start = 0;
		int32_t bytes = 0;
	};

	struct Playback
	{
		bool playing = false;
		bool dummyBusy = false;
		int32_t type = 0;
		int32_t cursor = 0;
		Take take;
	};

	enum class Queue
	{
		Saved,
		Neutral
	};

	struct Plan
	{
		bool resume = false;
		Queue player = Queue::Neutral;
		Queue dummy = Queue::Neutral;
	};

	bool CanResume(const Playback& saved, const Playback& live);
	bool CanRewind(const Playback& atStart, const Playback& live);
	Plan Decide(const Playback* saved, const Playback& live);
}
