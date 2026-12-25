#include "Training/SaveStates/TakeoverSaveStates.h"

#include "Core/CrossThread.h"
#include "Core/logger.h"
#include "Game/Replays/ReplayTakeover.h"
#include "Training/SaveStates/TakeoverSlots.h"

#include <atomic>

namespace {

constexpr int kNoRequest = -1;
constexpr int kStartOfTakeover = TakeoverSlots::kCount;

TakeoverSlots g_slots;
bool g_installed = false;
std::atomic<unsigned> g_mask{ 0 };
std::atomic<int> g_selected{ 0 };
RequestSlot<int, kNoRequest> g_saveRequest;
RequestSlot<int, kNoRequest> g_loadRequest;

const ReplaySnapshot* RestartPoint()
{
	return g_slots.RestartPoint();
}

void ForgetTakeover()
{
	g_saveRequest.Clear();
	g_loadRequest.Clear();

	if (g_slots.IsEmpty())
		return;

	g_slots.Clear();
	g_mask.store(0);
	g_selected.store(0);
}

void ServeSave(const TakeoverStatus& status)
{
	int slot = kNoRequest;

	if (!g_saveRequest.Take(slot) || !TakeoverSlots::CanSave(status))
		return;

	ReplaySnapshot snapshot = {};

	if (!ReplayTakeover::Capture(snapshot) || !g_slots.Store(slot, snapshot))
	{
		LOG("TakeoverSaveStates: slot %d was not saved (%d bytes)", slot + 1, snapshot.size);
		return;
	}

	g_mask.store(g_slots.Mask());
	LOG("TakeoverSaveStates: slot %d saved at replay frame %d (%d bytes)", slot + 1, snapshot.frame, snapshot.size);
}

void ServeLoad(const TakeoverStatus& status)
{
	int slot = kNoRequest;

	if (!g_loadRequest.Take(slot) || !TakeoverSlots::CanLoad(status))
		return;

	if (slot == kStartOfTakeover)
		g_slots.RestartFromStart();
	else if (!g_slots.RestartFrom(slot))
		return;

	if (!ReplayTakeover::Restart())
	{
		LOG("TakeoverSaveStates: the takeover could not restart");
		return;
	}

	const ReplaySnapshot* const point = g_slots.RestartPoint();
	LOG("TakeoverSaveStates: restarting from %s, replay frame %d", point == nullptr ? "the start" : "a saved state",
		point == nullptr ? 0 : point->frame);
}

}

bool TakeoverSaveStates::Install()
{
	g_installed = ReplayTakeover::Install(&RestartPoint);
	return g_installed;
}

bool TakeoverSaveStates::IsAvailable()
{
	return g_installed && TakeoverSlots::CanLoad(ReplayTakeover::Read());
}

bool TakeoverSaveStates::CanSave()
{
	return g_installed && TakeoverSlots::CanSave(ReplayTakeover::Read());
}

void TakeoverSaveStates::OnGameTick()
{
	if (!g_installed)
		return;

	const TakeoverStatus status = ReplayTakeover::Read();

	if (!status.active)
	{
		ForgetTakeover();
		return;
	}

	ServeSave(status);
	ServeLoad(status);
}

bool TakeoverSaveStates::HasSlot(int slot)
{
	return slot >= 0 && slot < TakeoverSlots::kCount && (g_mask.load() & (1u << slot)) != 0;
}

int TakeoverSaveStates::SelectedSlot()
{
	return g_selected.load();
}

bool TakeoverSaveStates::SelectSlot(int slot)
{
	if (slot < 0 || slot >= TakeoverSlots::kCount)
		return false;

	g_selected.store(slot);
	return true;
}

bool TakeoverSaveStates::SaveSlot(int slot)
{
	if (!CanSave() || !SelectSlot(slot))
		return false;

	g_saveRequest.Post(slot);
	return true;
}

bool TakeoverSaveStates::LoadSlot(int slot)
{
	if (!IsAvailable() || !HasSlot(slot))
		return false;

	SelectSlot(slot);
	g_loadRequest.Post(slot);
	return true;
}

bool TakeoverSaveStates::RestartFromStart()
{
	if (!IsAvailable())
		return false;

	g_loadRequest.Post(kStartOfTakeover);
	return true;
}
