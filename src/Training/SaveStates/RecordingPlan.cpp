#include "Training/SaveStates/RecordingPlan.h"

namespace {

constexpr int32_t kBytesPerFrame = 4;

bool SameTake(const RecordingPlan::Take& a, const RecordingPlan::Take& b)
{
	return a.start == b.start && a.bytes == b.bytes;
}

}

bool RecordingPlan::CanResume(const Playback& saved, const Playback& live)
{
	if (!saved.playing || !saved.dummyBusy || saved.type != live.type)
		return false;

	if (!SameTake(saved.take, live.take))
		return false;

	return saved.cursor >= 0 && saved.cursor < saved.take.bytes / kBytesPerFrame;
}

bool RecordingPlan::CanRewind(const Playback& atStart, const Playback& live)
{
	if (!atStart.playing && !live.playing)
		return false;

	return atStart.type == live.type && SameTake(atStart.take, live.take);
}

RecordingPlan::Plan RecordingPlan::Decide(const Playback* saved, const Playback& live)
{
	Plan plan;

	if (saved == nullptr)
		return plan;

	plan.resume = CanResume(*saved, live);
	plan.player = Queue::Saved;

	if (plan.resume || (!saved->playing && !live.playing))
		plan.dummy = Queue::Saved;

	return plan;
}
