#include "Training/SaveStates/SaveStateSlots.h"

#include "Game/Replays/ReplayTakeover.h"
#include "Training/SaveStates/TakeoverSaveStates.h"
#include "Training/SaveStates/TakeoverSlots.h"
#include "Training/SaveStates/TrainingSaveStates.h"

static_assert(TakeoverSlots::kCount == TrainingSaveStates::kSlotCount, "both share the slot hotkeys");

bool SaveStateSlots::IsAvailable()
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::IsAvailable() : TrainingSaveStates::IsAvailable();
}

bool SaveStateSlots::HasSlot(int slot)
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::HasSlot(slot) : TrainingSaveStates::HasSlot(slot);
}

int SaveStateSlots::SelectedSlot()
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::SelectedSlot() : TrainingSaveStates::SelectedSlot();
}

bool SaveStateSlots::SelectSlot(int slot)
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::SelectSlot(slot) : TrainingSaveStates::SelectSlot(slot);
}

bool SaveStateSlots::SaveSlot(int slot)
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::SaveSlot(slot) : TrainingSaveStates::SaveSlotDirect(slot);
}

bool SaveStateSlots::LoadSlot(int slot)
{
	return ReplayTakeover::IsActive() ? TakeoverSaveStates::LoadSlot(slot) : TrainingSaveStates::LoadSlotDirect(slot);
}
