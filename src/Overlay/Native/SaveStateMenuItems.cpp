#include "Overlay/Native/SaveStateMenuItems.h"

#include "Game/Menus/TrainingMenu.h"
#include "Training/SaveStates/TrainingSaveStates.h"

#include <cstdint>
#include <cstdio>

namespace {

constexpr int kSlotCount = TrainingSaveStates::kSlotCount;
constexpr int kSaveActionId = 0x1100;
constexpr int kLoadActionId = 0x1101;
constexpr int kFirstSlotId = 0x1110;
constexpr int kTotalItems = kSlotCount + 2;

constexpr uint32_t kColourDefault = 0xffffffffu;
constexpr uint32_t kColourSelected = 0xff64ffffu;
constexpr uint32_t kColourEmpty = 0xff909090u;

const TrainingMenu::PageSpec kPage = {
	"Save States",
	"Select a slot, then use Save state or Load state."
};

constexpr char kInfoSave[] = "Save the current battle state into the selected slot. Edit hotkeys in Config -> Binds.";
constexpr char kInfoLoad[] = "Load the selected slot and assign it to Reset. Edit hotkeys in Config -> Binds.";
constexpr char kInfoSlot[] = "Confirm to select this slot for Save, Load and Reset. Edit hotkeys in Config -> Binds.";

bool g_slotSaved[kSlotCount] = {};
char g_labels[kSlotCount][32] = {};

void RefreshItems()
{
	const int selected = TrainingSaveStates::SelectedSlot();

	for (int i = 0; i < kSlotCount; ++i)
	{
		const bool saved = TrainingSaveStates::HasSlot(i);
		if (saved != g_slotSaved[i])
		{
			g_slotSaved[i] = saved;
			sprintf_s(g_labels[i], saved ? "Slot %d  [Saved]" : "Slot %d  [Empty]", i + 1);
			TrainingMenu::SetItemWord(kFirstSlotId + i, g_labels[i]);
		}
	}

	const bool selectedHasState = selected >= 0 && selected < kSlotCount && g_slotSaved[selected];

	TrainingMenu::SetItemColour(kSaveActionId, kColourDefault);
	TrainingMenu::SetItemColour(kLoadActionId, selectedHasState ? kColourDefault : kColourEmpty);

	for (int i = 0; i < kSlotCount; ++i)
	{
		const uint32_t colour = i == selected ? kColourSelected
			: (g_slotSaved[i] ? kColourDefault : kColourEmpty);
		TrainingMenu::SetItemColour(kFirstSlotId + i, colour);
	}
}

class Client : public TrainingMenu::IClient
{
public:
	TrainingMenu::PageSpec Page() const override
	{
		return kPage;
	}

	int ItemCount() const override
	{
		TrainingSaveStates::SyncMatch();

		if (!TrainingSaveStates::IsAvailable())
			return 0;

		for (int i = 0; i < kSlotCount; ++i)
		{
			g_slotSaved[i] = TrainingSaveStates::HasSlot(i);
			sprintf_s(g_labels[i], g_slotSaved[i] ? "Slot %d  [Saved]" : "Slot %d  [Empty]", i + 1);
		}

		return kTotalItems;
	}

	TrainingMenu::ItemSpec Item(int index) const override
	{
		if (index == 0)
			return { kSaveActionId, "Save state", kInfoSave, nullptr, 0, 0, true };

		if (index == 1)
			return { kLoadActionId, "Load state", kInfoLoad, nullptr, 0, 0, true };

		const int slot = index - 2;
		if (slot < 0 || slot >= kSlotCount)
			return {};

		return { kFirstSlotId + slot, g_labels[slot], kInfoSlot, nullptr, 0, 0, true };
	}

	void BeforeUpdate() override
	{
		RefreshItems();
	}

	void AfterUpdate() override
	{
	}

	bool OnOpenPicker(int id) override
	{
		return id == kSaveActionId || id == kLoadActionId ||
			(id >= kFirstSlotId && id < kFirstSlotId + kSlotCount);
	}

	bool OnConfirm(int id) override
	{
		if (id == kSaveActionId)
			return TrainingSaveStates::RequestSave();

		if (id == kLoadActionId)
		{
			TrainingSaveStates::RequestLoad();
			return true;
		}

		const int slot = id - kFirstSlotId;
		if (slot < 0 || slot >= kSlotCount)
			return false;

		TrainingSaveStates::SelectSlot(slot);
		RefreshItems();
		return true;
	}
};

Client g_client;

}

bool SaveStateMenuItems::Install()
{
	return TrainingMenu::RegisterPage(&g_client);
}
