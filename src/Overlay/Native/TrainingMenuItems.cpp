#include "Overlay/Native/TrainingMenuItems.h"

#include "Core/Config/interfaces.h"
#include "Core/CrossThread.h"
#include "Core/Harness/CleanFrame.h"
#include "Core/ThreadRole.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Menus/TrainingMenu.h"
#include "Game/Menus/TrainingMenuPages.h"
#include "Network/OnlineTrainingBattle.h"
#include "Overlay/Guides/FrameMeterLegend.h"
#include "Overlay/Guides/HitboxLegend.h"
#include "Overlay/Hud/ChargeMeterHud.h"
#include "Overlay/Hud/FrameMeterHud.h"
#include "Overlay/Hud/GrdPopupHud.h"
#include "Overlay/Hud/HealthReadout.h"
#include "Overlay/Hud/ProrationHud.h"
#include "Overlay/Hud/ReloadMeterHud.h"
#include "Overlay/Native/GuideScreen.h"
#include "Overlay/Native/HudOpacityItems.h"
#include "Overlay/Native/OptionScreen.h"
#include "Overlay/Windows/HitboxOverlay.h"
#include "Training/CharacterDraw.h"
#include "Training/Meter/LateDefenceNotice.h"

#include <Windows.h>

#include <atomic>

namespace {

constexpr int kNoRequest = TrainingMenu::kNoValue;

const char* const kShowChoices[] = { "<GR_NM_NotShown>", "<GR_NM_Show>" };
constexpr int kShowChoiceCount = static_cast<int>(sizeof(kShowChoices) / sizeof(kShowChoices[0]));

constexpr int kItemIdHudOpacity = 0x1008;
constexpr int kItemIdCharacters = 0x1007;
constexpr int kItemIdLateDefence = 0x100B;
constexpr int kRowBattleSpeed = 0x4c;
constexpr int kRowSpecialTraining = 0x2a;
constexpr int kRowMissionMode = 9;
constexpr int kRowCharacterSelect = 10;
constexpr int kRowMainMenu = 0x5d;
constexpr DWORD kReturnConfirmMs = 3000;

const TrainingMenu::PageSpec kPage = { "Improvement Mod", "Settings added by UNI2 Improvement Mod." };

GuideScreen g_frameMeterGuide(&FrameMeterLegend::Get);
GuideScreen g_hitboxGuide(&HitboxLegend::Get);
OptionScreen g_hudOpacityScreen(HudOpacityItems::Client());

const TrainingMenu::ItemSpec kHudOpacityItem = { kItemIdHudOpacity, "HUD Opacity",
	"How see-through the menus, the HUD and the Training displays are. Confirm to change them.",
	nullptr, 0, 0, true };

const TrainingMenu::GameRowSpec kReturnRow = { kRowCharacterSelect, "Return to Room Lobby",
	"Take both players back to the room. The room stays open." };
const TrainingMenu::GameRowSpec kReturnConfirmRow = { kRowCharacterSelect, "Confirm: Return to Room",
	"Press confirm again to take both players back to the room." };

const TrainingMenu::GameRowSpec kOnlineTrainingRows[] = {
	kReturnRow,
	{ kRowMainMenu, nullptr, nullptr },
	{ kRowMissionMode, nullptr, nullptr },
	{ kRowBattleSpeed, nullptr, nullptr },
	{ kRowSpecialTraining, nullptr, nullptr },
};
constexpr int kOnlineTrainingRowCount = static_cast<int>(sizeof(kOnlineTrainingRows) / sizeof(kOnlineTrainingRows[0]));

struct Binding
{
	int id;
	const char* word;
	const char* info;
	bool (*read)();
	void (*write)(bool);
	GuideScreen* guide;
};

constexpr Binding kBindings[] = {
	{ 0x1001, "Frame Meter Display",
		"Toggle the mod's frame meter. Open menu shows what every colour and number means.",
		&FrameMeterHud::IsVisible, &FrameMeterHud::SetVisible, &g_frameMeterGuide },
	{ 0x1002, "Hitbox Display",
		"Toggle the mod's hitbox viewer. Open menu shows what every box means.",
		&HitboxOverlay::IsShown, &HitboxOverlay::SetShown, &g_hitboxGuide },
	{ 0x1003, "GRD Popups",
		"Show each GRD gain or loss, in blocks, above the GRD gauge.",
		&GrdPopupHud::IsVisible, &GrdPopupHud::SetVisible, nullptr },
	{ 0x1004, "GRD Timer",
		"Show the seconds left before the GRD circle closes, in the middle of the gauge.",
		&GrdPopupHud::IsTimerVisible, &GrdPopupHud::SetTimerVisible, nullptr },
	{ 0x1005, "Health Values",
		"Show the exact health under each health bar.",
		&HealthReadout::IsVisible, &HealthReadout::SetVisible, nullptr },
	{ 0x1006, "Proration Display",
		"Show the proration the combo timer and the move count put on the next hit, under Damage info.",
		&ProrationHud::IsVisible, &ProrationHud::SetVisible, nullptr },
	{ 0x1009, "Charge Meter",
		"Show directional charge bars and charge partitioning for Vatista and Waldstein.",
		&ChargeMeterHud::IsVisible, &ChargeMeterHud::SetVisible, nullptr },
	{ 0x100A, "Reload Meter",
		"Show Eltnum's active reload frame, early/late offset, hit rate and average.",
		&ReloadMeterHud::IsVisible, &ReloadMeterHud::SetVisible, nullptr },
	{ kItemIdLateDefence, "Late Block and Tech",
		"Show how many frames late you blocked or teched a throw, in the game's messages.",
		&LateDefenceNotice::IsVisible, &LateDefenceNotice::SetVisible, nullptr },
	{ kItemIdCharacters, "Characters and Effects",
		"Hide the characters, their shadows and the effects, so only the stage is drawn.",
		[]() { return !(CharacterDraw::IsHidden() && CharacterDraw::EffectsHidden()); },
		[](bool shown) { CharacterDraw::SetHidden(!shown); CharacterDraw::SetEffectsHidden(!shown); }, nullptr },
};

constexpr int kBindingCount = static_cast<int>(sizeof(kBindings) / sizeof(kBindings[0]));
constexpr int kOnlineBindingCount = kBindingCount - 2;
static_assert(kBindings[kOnlineBindingCount].id == kItemIdLateDefence &&
	kBindings[kOnlineBindingCount + 1].id == kItemIdCharacters, "the offline-only rows have to stay last");

std::atomic<int> g_shown[kBindingCount];
RequestSlot<int, kNoRequest> g_requested[kBindingCount];
class Client : public TrainingMenu::IClient
{
public:
	TrainingMenu::PageSpec Page() const override
	{
		return kPage;
	}

	int ItemCount() const override
	{
		if (g_modVals.streamerMode)
			return 0;

		if (OnlineTrainingBattle::IsActive())
			return kOnlineBindingCount;

		return OnlineState::IsOnline() ? 0 : kBindingCount + 1;
	}

	TrainingMenu::ItemSpec Item(int index) const override
	{
		if (index < kBindingCount)
		{
			const Binding& binding = kBindings[index];
			return { binding.id, binding.word, binding.info, kShowChoices, kShowChoiceCount,
				g_shown[index].load() };
		}

		return kHudOpacityItem;
	}

	int GameRowCount() const override
	{
		return OnlineTrainingBattle::IsActive() && !g_modVals.streamerMode ? kOnlineTrainingRowCount : 0;
	}

	TrainingMenu::GameRowSpec GameRow(int index) const override
	{
		return kOnlineTrainingRows[index];
	}

	unsigned HiddenGamePages() const override
	{
		return OnlineTrainingBattle::HidesGauges() ? TrainingMenuPages::Bit(TrainingMenuPages::kGauges) : 0;
	}

	bool OnConfirmGameRow(int id) override
	{
		if (id != kRowCharacterSelect || !OnlineTrainingBattle::IsActive())
			return false;

		if (!m_returnArmed)
		{
			m_returnArmed = true;
			m_returnArmedMs = GetTickCount();
			TrainingMenu::LabelItem(kReturnConfirmRow.id, kReturnConfirmRow.word, kReturnConfirmRow.info);
			return true;
		}

		m_returnArmed = false;
		OnlineTrainingBattle::RequestReturnToRoom();
		return true;
	}

	void BeforeUpdate() override
	{
		for (int i = 0; i < kBindingCount; ++i)
		{
			if (!g_requested[i].IsPending())
				TrainingMenu::SetValue(kBindings[i].id, g_shown[i].load());
		}

		if (!m_returnArmed || GetTickCount() - m_returnArmedMs < kReturnConfirmMs)
			return;

		m_returnArmed = false;

		if (OnlineTrainingBattle::IsActive())
			TrainingMenu::LabelItem(kReturnRow.id, kReturnRow.word, kReturnRow.info);
	}

	void AfterUpdate() override
	{
		for (int i = 0; i < kBindingCount; ++i)
		{
			const int value = TrainingMenu::GetValue(kBindings[i].id);

			if (value == TrainingMenu::kNoValue || value == g_shown[i].load())
				continue;

			g_requested[i].Post(value);
			g_shown[i].store(value);
		}
	}

	bool OnOpenPicker(int id) override
	{
		for (const Binding& binding : kBindings)
		{
			if (binding.id == id)
				return Open(binding.guide);
		}

		return false;
	}

	bool OnConfirm(int id) override
	{
		if (id == kItemIdHudOpacity)
			return Open(&g_hudOpacityScreen);

		return false;
	}

private:
	bool m_returnArmed = false;
	DWORD m_returnArmedMs = 0;

	template <typename Screen>
	static bool Open(Screen* screen)
	{
		if (screen == nullptr)
			return true;

		screen->Open();
		TrainingMenu::OpenModal(screen);
		return true;
	}
};

Client g_client;

}

bool TrainingMenuItems::Install()
{
	for (int i = 0; i < kBindingCount; ++i)
	{
		g_shown[i].store(0);
		g_requested[i].Clear();
	}

	return TrainingMenu::Install(&g_client);
}

void TrainingMenuItems::OnFrame()
{
	EXPECT_THREAD(ThreadRole::Role_Render);

	for (int i = 0; i < kBindingCount; ++i)
	{
		int requested = kNoRequest;

		if (g_requested[i].Take(requested))
			kBindings[i].write(requested != 0);

		g_shown[i].store(kBindings[i].read() ? 1 : 0);
	}
}

void TrainingMenuItems::Render(IDirect3DDevice9* device)
{
	g_hudOpacityScreen.Render(device);

	for (const Binding& binding : kBindings)
	{
		if (binding.guide != nullptr)
			binding.guide->Render(device);
	}
}
