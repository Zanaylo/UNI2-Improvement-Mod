#include "Game/Menus/TrainingMenu.h"

#include "Core/ThreadRole.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/TrainingMenuPages.h"
#include "Hooks/GameHook.h"
#include "Hooks/HookManager.h"
#include "Game/Engine/CodeSignatures.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <intrin.h>

namespace {

constexpr DWORD kActiveMs = 250;
constexpr int kLastSlot = GameOffsets::kTrainingMenuPageCount - 1;
constexpr int kMaxExtraPages = 4;
constexpr int kAppendFaulted = -1;
constexpr int kMaxRows = 32;

struct MenuItem
{
	uint32_t head;
	const char* word;
	const char* info;
	int id;
	int type;
	uint32_t colour;
	int shown;
	int maximum;
	int gauge;
	int current;
	MenuItem** choicesBegin;
	MenuItem** choicesEnd;
	MenuItem** choicesCapacity;
};

static_assert(sizeof(MenuItem) == 0x34, "the game's menu item is 0x34 bytes");

struct GameVector
{
	void** begin;
	void** end;
	void** capacity;

	int Count() const
	{
		return static_cast<int>(end - begin);
	}
};

static_assert(sizeof(GameVector) == GameOffsets::kTrainingMenuVectorStride,
	"the menu's page vectors are 12 bytes apart");

struct RowList
{
	int rows[kMaxRows];
	int count;
	int title;
};

struct ExtraPages
{
	bool ready;
	int pageCount;
	int activeExtra;
	RowList game;
	RowList pages[kMaxExtraPages];
	TrainingMenu::IClient* clients[kMaxExtraPages];
	int cursors[kMaxExtraPages];
};

struct PageMemory
{
	int lastExtra;
	bool restorePending;
};

struct WindowState
{
	int active;
	int shown;
};

typedef int(__fastcall* BuildFn)(void* self, void* unused);
typedef void(__fastcall* UpdateFn)(void* self, void* unused);
typedef int(__fastcall* OpenPickerFn)(void* self, void* unused, int id, int flag);
typedef int(__fastcall* TurnPageFn)(void* self, void* unused, int delta);
typedef int(__fastcall* ResetPageFn)(void* self, void* unused, int page);
typedef int(__fastcall* CloseFn)(void* self, void* unused, int actionId);
typedef void(__fastcall* PushItemFn)(void* self, void* unused, const MenuItem* item);
typedef void(__fastcall* SetTextFn)(void* self, void* unused, const char* text);
typedef void*(__fastcall* ReallocateFn)(void* self, void* unused, void* where, const void* value);

GameHook<BuildFn> g_buildHook("TrainingMenuBuild");
GameHook<UpdateFn> g_updateHook("TrainingMenuUpdate");
GameHook<OpenPickerFn> g_pickerHook("TrainingMenuOpenPicker");
GameHook<TurnPageFn> g_turnHook("TrainingMenuTurnPage");
GameHook<ResetPageFn> g_resetHook("TrainingMenuResetPage");
void* g_dotsOriginal = nullptr;

TrainingMenu::IClient* g_clients[kMaxExtraPages] = {};
int g_clientCount = 0;
bool g_installed = false;
std::atomic<TrainingMenu::IModal*> g_modal{ nullptr };
std::atomic<DWORD> g_lastUpdate{ 0 };
void* g_menu = nullptr;
void* g_lastUpdated = nullptr;
ExtraPages g_extra = {};
std::atomic<void*> g_owner{ nullptr };
std::atomic<bool> g_reloadRequested{ false };
PageMemory g_memory = { -1, false };
WindowState g_heldWindow = {};

std::atomic<long> g_builds{ 0 };
char g_status[160] = "the training menu is not where this game version expects it";

template <typename T>
T& Field(void* menu, uintptr_t offset)
{
	return *reinterpret_cast<T*>(static_cast<uint8_t*>(menu) + offset);
}

GameVector* Pages(void* menu)
{
	return &Field<GameVector>(menu, GameOffsets::kTrainingMenuPages);
}

GameVector* SelectableRows(void* menu)
{
	return &Field<GameVector>(menu, GameOffsets::kTrainingMenuSelectable);
}

GameVector& Titles(void* menu)
{
	return Field<GameVector>(menu, GameOffsets::kTrainingMenuTitles);
}

int& SlotTitle(void* menu)
{
	return reinterpret_cast<int*>(Titles(menu).begin)[kLastSlot];
}

bool Intact(void* menu)
{
	if (Field<int>(menu, GameOffsets::kTrainingMenuBuilt) != 1)
		return false;

	const GameVector& titles = Titles(menu);
	const GameVector& rows = SelectableRows(menu)[kLastSlot];

	return titles.begin != nullptr && titles.Count() >= GameOffsets::kTrainingMenuPageCount &&
		rows.begin != nullptr && rows.end >= rows.begin;
}

bool HoldsMenu(void* menu)
{
	return menu != nullptr && g_extra.ready && g_owner.load() == menu && Intact(menu);
}

bool HoldsLiveMenu()
{
	void* live = nullptr;

	if (!TryReadMemory(&live, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kTrainingMenuInstance)),
		sizeof(live)))
		return false;

	return live != nullptr && g_owner.load() == live && g_extra.ready;
}

int ChoiceCount(const MenuItem& item)
{
	return item.choicesBegin == nullptr ? 0 : static_cast<int>(item.choicesEnd - item.choicesBegin);
}

MenuItem* FindItem(void* menu, int id)
{
	GameVector* const pages = Pages(menu);

	for (int page = 0; page < GameOffsets::kTrainingMenuPageCount; ++page)
	{
		for (void** at = pages[page].begin; at != pages[page].end; ++at)
		{
			MenuItem* const item = static_cast<MenuItem*>(*at);

			if (item != nullptr && item->id == id)
				return item;
		}
	}

	return nullptr;
}

MenuItem* FindList(void* menu, int id)
{
	if (menu == nullptr)
		return nullptr;

	MenuItem* const item = FindItem(menu, id);

	if (item == nullptr || item->type != GameOffsets::kMenuItemTypeList)
		return nullptr;

	return item;
}

bool HasChoices(const MenuItem& item)
{
	return item.type >= GameOffsets::kMenuItemTypeAction && item.type < GameOffsets::kMenuItemTypeGauge;
}

const MenuItem* CurrentChoice(const MenuItem& item)
{
	return HasChoices(item) && item.current >= 0 && item.current < ChoiceCount(item)
		? item.choicesBegin[item.current]
		: nullptr;
}

const char* TextOrEmpty(const char* text)
{
	return text != nullptr ? text : "";
}

bool ReadItem(void* menu, int id, int& value)
{
	const MenuItem* const item = FindItem(menu, id);

	if (item == nullptr)
		return false;

	if (item->type == GameOffsets::kMenuItemTypeGauge)
	{
		value = item->current;
		return true;
	}

	const MenuItem* const choice = CurrentChoice(*item);

	if (choice == nullptr)
		return false;

	value = choice->id;
	return true;
}

bool WriteItem(void* menu, int id, int value)
{
	MenuItem* const item = FindItem(menu, id);

	if (item == nullptr)
		return false;

	if (item->type == GameOffsets::kMenuItemTypeGauge)
	{
		item->current = value;
		return true;
	}

	for (int i = 0; HasChoices(*item) && i < ChoiceCount(*item); ++i)
	{
		if (item->choicesBegin[i]->id != value)
			continue;

		item->current = i;
		return true;
	}

	return false;
}

// Zero is "random" and negative ids are the automatic choices of the lists.
bool RandomItem(void* menu, int id, int& value)
{
	const MenuItem* const item = FindItem(menu, id);
	const int count = item != nullptr && HasChoices(*item) ? ChoiceCount(*item) : 0;
	const int start = count > 0 ? static_cast<int>(GetTickCount() % static_cast<DWORD>(count)) : 0;

	for (int i = 0; i < count; ++i)
	{
		const MenuItem* const choice = item->choicesBegin[(start + i) % count];

		if (choice->id <= 0)
			continue;

		value = choice->id;
		return true;
	}

	return false;
}

TrainingMenu::ShownRow DescribeRow(const MenuItem& item)
{
	const MenuItem* const choice = CurrentChoice(item);

	return { item.id, TextOrEmpty(item.word), choice != nullptr ? TextOrEmpty(choice->word) : nullptr,
		item.type == GameOffsets::kMenuItemTypeGauge ? item.current : TrainingMenu::kNoValue };
}

bool DescribePage(void* menu, TrainingMenu::ShownPage& out)
{
	const int page = Field<int>(menu, GameOffsets::kTrainingMenuPage);

	if (page < 0 || page >= GameOffsets::kTrainingMenuPageCount)
		return false;

	const GameVector& items = Pages(menu)[page];
	const GameVector& rows = SelectableRows(menu)[page];
	const int title = reinterpret_cast<const int*>(Titles(menu).begin)[page];
	const int cursor = Field<int>(menu, GameOffsets::kTrainingMenuCursor);
	const int scroll = Field<int>(menu, GameOffsets::kTrainingMenuScroll);
	const int first = scroll > 0 && scroll < rows.Count() ? scroll : 0;

	out.title = title >= 0 && title < items.Count()
		? TextOrEmpty(static_cast<const MenuItem*>(items.begin[title])->word)
		: "";
	out.rowCount = 0;
	out.cursor = TrainingMenu::kNoValue;

	for (int i = first; i < rows.Count() && out.rowCount < TrainingMenu::kShownRows; ++i)
	{
		const int index = *reinterpret_cast<const int*>(rows.begin + i);

		if (index < 0 || index >= items.Count() || items.begin[index] == nullptr)
			continue;

		if (i == cursor)
			out.cursor = out.rowCount;

		out.rows[out.rowCount++] = DescribeRow(*static_cast<const MenuItem*>(items.begin[index]));
	}

	return true;
}

MenuItem Blank()
{
	MenuItem item = {};
	item.id = TrainingMenu::kNoValue;
	item.colour = GameOffsets::kMenuItemDefaultColour;
	item.shown = 1;

	return item;
}

template <typename Fn>
Fn GameFunction(uintptr_t rva)
{
	const uintptr_t address = CodeSignatures::Address(rva);

	return IsAddressInGameModule(address) ? reinterpret_cast<Fn>(address) : nullptr;
}

bool PushItem(GameVector& page, const MenuItem& item)
{
	const PushItemFn push = GameFunction<PushItemFn>(GameOffsets::kFnMenuItemPush);

	if (push == nullptr)
		return false;

	const int before = page.Count();
	push(&page, nullptr, &item);

	return page.Count() == before + 1;
}

bool PushRow(GameVector& rows, int index)
{
	if (rows.end != rows.capacity)
	{
		*reinterpret_cast<int*>(rows.end) = index;
		++rows.end;
		return true;
	}

	const ReallocateFn reallocate = GameFunction<ReallocateFn>(GameOffsets::kFnVectorReallocate);

	if (reallocate == nullptr)
		return false;

	reallocate(&rows, nullptr, rows.end, &index);
	return true;
}

void ReadRows(const GameVector& rows, RowList& out)
{
	out.count = 0;

	for (void** at = rows.begin; at != rows.end && out.count < kMaxRows; ++at)
		out.rows[out.count++] = *reinterpret_cast<int*>(at);
}

void AssignRows(GameVector& rows, const RowList& list)
{
	rows.end = rows.begin;

	for (int i = 0; i < list.count; ++i)
		PushRow(rows, list.rows[i]);
}

void ClampCursor(void* menu)
{
	const int page = Field<int>(menu, GameOffsets::kTrainingMenuPage);

	if (page < 0 || page >= GameOffsets::kTrainingMenuPageCount)
		return;

	const int count = SelectableRows(menu)[page].Count();
	int& cursor = Field<int>(menu, GameOffsets::kTrainingMenuCursor);

	if (cursor >= 0 && cursor < count)
		return;

	cursor = 0;
	Field<int>(menu, GameOffsets::kTrainingMenuCursorShown) = 0;
}

bool SwapRows(void* menu, const RowList& list)
{
	__try
	{
		AssignRows(SelectableRows(menu)[kLastSlot], list);
		SlotTitle(menu) = list.title;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

void Disown(const char* why)
{
	g_owner.store(nullptr);
	g_extra.ready = false;
	g_extra.pageCount = 0;
	g_extra.activeExtra = -1;

	sprintf_s(g_status, "the mod's pages were withdrawn: %s", why);
	LOG("TrainingMenu: %s", g_status);
}

void ShowExtra(void* menu, int extraIndex)
{
	if (!HoldsMenu(menu))
		return;

	const int wanted = (extraIndex >= 0 && extraIndex < g_extra.pageCount) ? extraIndex : -1;

	if (g_extra.activeExtra == wanted)
		return;

	if (g_extra.activeExtra >= 0 && g_extra.activeExtra < g_extra.pageCount)
		g_extra.cursors[g_extra.activeExtra] = Field<int>(menu, GameOffsets::kTrainingMenuCursor);

	if (!SwapRows(menu, wanted < 0 ? g_extra.game : g_extra.pages[wanted]))
	{
		Disown("swapping its rows faulted");
		return;
	}

	g_extra.activeExtra = wanted;

	if (wanted >= 0)
	{
		Field<int>(menu, GameOffsets::kTrainingMenuCursor) = g_extra.cursors[wanted];
		Field<int>(menu, GameOffsets::kTrainingMenuCursorShown) = g_extra.cursors[wanted];
	}

	ClampCursor(menu);
}

int LogicalPage(void* menu)
{
	const int page = Field<int>(menu, GameOffsets::kTrainingMenuPage);

	return page == kLastSlot && HoldsMenu(menu) && g_extra.activeExtra >= 0
		? GameOffsets::kTrainingMenuPageCount + g_extra.activeExtra
		: page;
}

void RememberPage(void* menu)
{
	if (!HoldsMenu(menu) || Field<int>(menu, GameOffsets::kTrainingMenuWindowActive) == 0)
		return;

	if (g_memory.restorePending)
	{
		g_memory.restorePending = false;

		if (g_memory.lastExtra >= 0 && g_memory.lastExtra < g_extra.pageCount &&
			Field<int>(menu, GameOffsets::kTrainingMenuPage) == kLastSlot)
		{
			ShowExtra(menu, g_memory.lastExtra);
		}
	}

	const int logical = LogicalPage(menu);
	g_memory.lastExtra = logical >= GameOffsets::kTrainingMenuPageCount
		? logical - GameOffsets::kTrainingMenuPageCount
		: -1;
}

unsigned HiddenPages()
{
	unsigned hidden = 0;

	for (int i = 0; i < g_clientCount; ++i)
		hidden |= g_clients[i]->HiddenGamePages();

	return hidden;
}

int Physical(int logical)
{
	return logical < kLastSlot ? logical : kLastSlot;
}

bool Append(GameVector& page, const TrainingMenu::ItemSpec& spec)
{
	const int wanted = spec.action ? 0 : spec.choiceCount;
	const int count = wanted < TrainingMenu::kMaxChoices ? wanted : TrainingMenu::kMaxChoices;

	MenuItem choices[TrainingMenu::kMaxChoices] = {};
	MenuItem* pointers[TrainingMenu::kMaxChoices] = {};

	for (int i = 0; i < count; ++i)
	{
		choices[i] = Blank();
		choices[i].word = spec.choices[i];
		choices[i].id = i;
		pointers[i] = &choices[i];
	}

	MenuItem item = Blank();
	item.word = spec.word;
	item.info = spec.info;
	item.id = spec.id;
	item.type = spec.action ? GameOffsets::kMenuItemTypeAction : GameOffsets::kMenuItemTypeList;
	item.current = spec.value >= 0 && spec.value < count ? spec.value : 0;
	item.choicesBegin = pointers;
	item.choicesEnd = pointers + count;
	item.choicesCapacity = pointers + count;

	return PushItem(page, item);
}

bool AppendTitle(GameVector& page, const TrainingMenu::PageSpec& spec)
{
	MenuItem title = Blank();
	title.word = spec.title;
	title.info = spec.info;
	title.type = GameOffsets::kMenuItemTypeTitle;

	return PushItem(page, title);
}

void HideRow(void* menu, int id)
{
	for (int page = 0; page < GameOffsets::kTrainingMenuPageCount; ++page)
	{
		const GameVector& items = Pages(menu)[page];
		GameVector& rows = SelectableRows(menu)[page];

		if (rows.Count() > kMaxRows)
			continue;

		RowList kept = {};
		ReadRows(rows, kept);
		int count = 0;

		for (int i = 0; i < kept.count; ++i)
		{
			const int index = kept.rows[i];
			const MenuItem* const item = index >= 0 && index < items.Count()
				? static_cast<const MenuItem*>(items.begin[index])
				: nullptr;

			if (item == nullptr || item->id != id)
				kept.rows[count++] = index;
		}

		if (count == kept.count || count == 0)
			continue;

		kept.count = count;
		AssignRows(rows, kept);
	}
}

// The game frees both texts when the menu closes; a pointer into the mod here corrupted the heap (0xc0000374).
bool Label(MenuItem& item, const char* word, const char* info)
{
	const SetTextFn setWord = GameFunction<SetTextFn>(GameOffsets::kFnMenuItemSetWord);
	const SetTextFn setInfo = GameFunction<SetTextFn>(GameOffsets::kFnMenuItemSetInfo);

	if (setWord == nullptr || setInfo == nullptr)
		return false;

	setWord(&item, nullptr, word);
	setInfo(&item, nullptr, info);
	return true;
}

void ChangeGameRows(void* menu)
{
	for (int c = 0; c < g_clientCount; ++c)
	{
		const TrainingMenu::IClient* const client = g_clients[c];
		const int count = client != nullptr ? client->GameRowCount() : 0;

		for (int i = 0; i < count; ++i)
		{
			const TrainingMenu::GameRowSpec row = client->GameRow(i);

			if (row.word == nullptr)
			{
				HideRow(menu, row.id);
				continue;
			}

			if (MenuItem* const item = FindItem(menu, row.id))
				Label(*item, row.word, row.info);
		}
	}
}

void ChangeGameRowsGuarded(void* menu)
{
	__try
	{
		ChangeGameRows(menu);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		LOG("TrainingMenu: changing the game's rows faulted");
	}
}

int AppendPages(void* menu)
{
	GameVector& page = Pages(menu)[kLastSlot];

	ReadRows(SelectableRows(menu)[kLastSlot], g_extra.game);
	g_extra.game.title = SlotTitle(menu);
	g_extra.pageCount = 0;
	g_extra.activeExtra = -1;

	int totalItems = 0;

	for (int c = 0; c < g_clientCount && g_extra.pageCount < kMaxExtraPages; ++c)
	{
		TrainingMenu::IClient* const client = g_clients[c];

		if (client == nullptr)
			continue;

		const int requested = client->ItemCount();
		const int count = requested < TrainingMenu::kMaxItems ? requested : TrainingMenu::kMaxItems;

		if (count <= 0 || FindItem(menu, client->Item(0).id) != nullptr)
			continue;

		if (!AppendTitle(page, client->Page()))
			continue;

		RowList& target = g_extra.pages[g_extra.pageCount];
		target.title = page.Count() - 1;
		target.count = 0;

		for (int i = 0; i < count; ++i)
		{
			if (!Append(page, client->Item(i)))
				break;

			target.rows[target.count++] = page.Count() - 1;
		}

		if (target.count > 0)
		{
			g_extra.clients[g_extra.pageCount] = client;
			g_extra.cursors[g_extra.pageCount] = 0;
			++g_extra.pageCount;
			totalItems += target.count;
		}
	}

	g_extra.ready = g_extra.pageCount > 0;
	return totalItems;
}

int AppendPageGuarded(void* menu)
{
	__try
	{
		return AppendPages(menu);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		g_extra.ready = false;
		g_extra.pageCount = 0;
		g_extra.activeExtra = -1;
		return kAppendFaulted;
	}
}

void HoldWindow(void* menu)
{
	int& active = Field<int>(menu, GameOffsets::kTrainingMenuWindowActive);
	int& shown = Field<int>(menu, GameOffsets::kTrainingMenuWindowShown);

	g_heldWindow = { active, shown };
	active = 0;
	shown = 0;
}

void ReleaseWindow(void* menu)
{
	Field<int>(menu, GameOffsets::kTrainingMenuWindowActive) = g_heldWindow.active;
	Field<int>(menu, GameOffsets::kTrainingMenuWindowShown) = g_heldWindow.shown;
}

void CloseModal(void* menu)
{
	TrainingMenu::IModal* const modal = g_modal.exchange(nullptr);

	if (modal == nullptr)
		return;

	modal->Close();

	if (menu != nullptr)
		ReleaseWindow(menu);
}

int Player(void* menu)
{
	return Field<int>(menu, GameOffsets::kTrainingMenuPlayer);
}

int SelectedId(void* menu)
{
	const int page = Field<int>(menu, GameOffsets::kTrainingMenuPage);
	const int cursor = Field<int>(menu, GameOffsets::kTrainingMenuCursor);

	if (page < 0 || page >= GameOffsets::kTrainingMenuPageCount)
		return TrainingMenu::kNoValue;

	const GameVector& rows = SelectableRows(menu)[page];
	const GameVector& items = Pages(menu)[page];

	if (cursor < 0 || cursor >= rows.Count())
		return TrainingMenu::kNoValue;

	const int index = *reinterpret_cast<const int*>(rows.begin + cursor);

	if (index < 0 || index >= items.Count() || items.begin[index] == nullptr)
		return TrainingMenu::kNoValue;

	return static_cast<const MenuItem*>(items.begin[index])->id;
}

bool ConfirmedModRow(void* menu)
{
	if (!HoldsMenu(menu) || g_extra.activeExtra < 0 || g_extra.activeExtra >= g_extra.pageCount ||
		Field<int>(menu, GameOffsets::kTrainingMenuWindowActive) == 0)
	{
		return false;
	}

	TrainingMenu::IClient* const client = g_extra.clients[g_extra.activeExtra];

	if (client == nullptr)
		return false;

	MenuInput::State input = {};

	return MenuInput::Read(Player(menu), input) && input.confirm && client->OnConfirm(SelectedId(menu));
}

bool ConfirmedGameRow(void* menu)
{
	if ((HoldsMenu(menu) && g_extra.activeExtra >= 0) || Field<int>(menu, GameOffsets::kTrainingMenuWindowActive) == 0)
		return false;

	bool wanted = false;

	for (int c = 0; c < g_clientCount; ++c)
		wanted = wanted || (g_clients[c] != nullptr && g_clients[c]->GameRowCount() > 0);

	MenuInput::State input = {};

	if (!wanted || !MenuInput::Read(Player(menu), input) || !input.confirm)
		return false;

	const int id = SelectedId(menu);

	for (int c = 0; c < g_clientCount; ++c)
	{
		if (g_clients[c] != nullptr && g_clients[c]->OnConfirmGameRow(id))
			return true;
	}

	return false;
}

bool HoldForModal(void* menu)
{
	TrainingMenu::IModal* const modal = g_modal.load();

	if (modal == nullptr)
		return false;

	if (modal->IsOpen())
	{
		MenuInput::State input = {};
		MenuInput::Read(Player(menu), input);
		modal->Update(input);
	}

	if (!modal->IsOpen())
	{
		g_modal.store(nullptr);
		ReleaseWindow(menu);
	}

	return true;
}

void ReportBuild(int added)
{
	if (added == kAppendFaulted)
	{
		sprintf_s(g_status, "adding the mod's page faulted, the game's menu is unchanged");
		LOG("TrainingMenu: %s", g_status);
		return;
	}

	sprintf_s(g_status, "%d item(s) across %d extra page(s) of the training menu", added, g_extra.pageCount);

	if (g_builds.load() == 1)
		LOG("TrainingMenu: the game built its menu, %s", g_status);
}

int __fastcall HookedBuild(void* menu, void* unused)
{
	g_owner.store(nullptr);
	g_lastUpdated = nullptr;

	const int built = g_buildHook.Original()(menu, unused);

	g_builds.fetch_add(1);
	CloseModal(nullptr);
	g_extra = {};
	g_extra.activeExtra = -1;

	if (built == 0)
		return built;

	ChangeGameRowsGuarded(menu);
	ReportBuild(AppendPageGuarded(menu));

	if (!g_extra.ready)
		return built;

	g_memory.restorePending = true;
	g_owner.store(menu);
	return built;
}

bool CallSlot1Guarded(void* menu)
{
	__try
	{
		void** const vtable = *reinterpret_cast<void***>(menu);

		if (vtable == nullptr)
			return false;

		const uintptr_t entry = reinterpret_cast<uintptr_t>(vtable[1]);

		if (!IsAddressInGameModule(entry))
			return false;

		reinterpret_cast<BuildFn>(entry)(menu, nullptr);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

void ReloadOpenMenuIfRequested(void* menu)
{
	if (!g_reloadRequested.exchange(false))
		return;

	const int previousExtra = g_extra.activeExtra;

	if (previousExtra >= 0)
		ShowExtra(menu, -1);

	const int scroll = Field<int>(menu, GameOffsets::kTrainingMenuScroll);
	const int pageBase = Field<int>(menu, GameOffsets::kTrainingMenuPageBase);
	const int cursor = Field<int>(menu, GameOffsets::kTrainingMenuCursor);
	const int cursorShown = Field<int>(menu, GameOffsets::kTrainingMenuCursorShown);
	const int page = Field<int>(menu, GameOffsets::kTrainingMenuPage);
	const int pageShown = Field<int>(menu, GameOffsets::kTrainingMenuPageShown);
	const int pageAnim = Field<int>(menu, GameOffsets::kTrainingMenuPageAnim);

	CallSlot1Guarded(menu);

	Field<int>(menu, GameOffsets::kTrainingMenuScroll) = scroll;
	Field<int>(menu, GameOffsets::kTrainingMenuPageBase) = pageBase;
	Field<int>(menu, GameOffsets::kTrainingMenuCursor) = cursor;
	Field<int>(menu, GameOffsets::kTrainingMenuCursorShown) = cursorShown;
	Field<int>(menu, GameOffsets::kTrainingMenuPage) = page;
	Field<int>(menu, GameOffsets::kTrainingMenuPageShown) = pageShown;
	Field<int>(menu, GameOffsets::kTrainingMenuPageAnim) = pageAnim;

	if (previousExtra >= 0)
		ShowExtra(menu, previousExtra);
}

void __fastcall HookedUpdate(void* menu, void* unused)
{
	EXPECT_THREAD(ThreadRole::Role_Game);

	const DWORD now = GetTickCount();

	if (now - g_lastUpdate.exchange(now) > kActiveMs)
		CloseModal(menu);

	g_menu = menu;
	g_lastUpdated = menu;
	ReloadOpenMenuIfRequested(menu);

	if (!HoldForModal(menu) && !ConfirmedModRow(menu) && !ConfirmedGameRow(menu))
	{
		ClampCursor(menu);

		for (int i = 0; i < g_extra.pageCount; ++i)
		{
			if (g_extra.clients[i] != nullptr)
				g_extra.clients[i]->BeforeUpdate();
		}

		g_updateHook.Original()(menu, unused);

		for (int i = 0; i < g_extra.pageCount; ++i)
		{
			if (g_extra.clients[i] != nullptr)
				g_extra.clients[i]->AfterUpdate();
		}

		if (Field<int>(menu, GameOffsets::kTrainingMenuPage) != kLastSlot)
			ShowExtra(menu, -1);

		RememberPage(menu);
	}

	g_menu = nullptr;
}

int __fastcall HookedOpenPicker(void* menu, void* unused, int id, int flag)
{
	for (int i = 0; i < g_extra.pageCount; ++i)
	{
		if (g_extra.clients[i] != nullptr && g_extra.clients[i]->OnOpenPicker(id))
			return 1;
	}

	return g_pickerHook.Original()(menu, unused, id, flag);
}

int __fastcall HookedTurnPage(void* menu, void* unused, int delta)
{
	const bool held = HoldsMenu(menu);
	const unsigned hidden = HiddenPages();

	if (delta == 0 || (!held && hidden == 0))
		return g_turnHook.Original()(menu, unused, delta);

	const int total = GameOffsets::kTrainingMenuPageCount + (held ? g_extra.pageCount : 0);
	const int from = LogicalPage(menu);
	const int to = delta == GameOffsets::kTrainingMenuFirstPageDelta ? 0
		: TrainingMenuPages::Next(from, delta > 0 ? 1 : -1, total, hidden);
	const int nextExtra = to >= GameOffsets::kTrainingMenuPageCount
		? to - GameOffsets::kTrainingMenuPageCount
		: -1;

	ShowExtra(menu, nextExtra);

	if (delta != GameOffsets::kTrainingMenuFirstPageDelta)
		Field<int>(menu, GameOffsets::kTrainingMenuPageBase) = Physical(to) - delta;

	const int result = g_turnHook.Original()(menu, unused, delta);

	if (nextExtra >= 0 && nextExtra < g_extra.pageCount)
	{
		Field<int>(menu, GameOffsets::kTrainingMenuCursor) = g_extra.cursors[nextExtra];
		Field<int>(menu, GameOffsets::kTrainingMenuCursorShown) = g_extra.cursors[nextExtra];
	}

	if (held)
		ClampCursor(menu);

	return result;
}

int __fastcall HookedResetPage(void* menu, void* unused, int page)
{
	const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress()) - GetGameBaseAddress();

	if (!HoldsMenu(menu) || page != kLastSlot || caller != GameOffsets::kTrainingMenuResetAllReturn)
		return g_resetHook.Original()(menu, unused, page);

	const int previous = g_extra.activeExtra;

	for (int index = -1; index < g_extra.pageCount; ++index)
	{
		if (index == previous)
			continue;

		ShowExtra(menu, index);
		g_resetHook.Original()(menu, unused, page);
	}

	ShowExtra(menu, previous);
	return g_resetHook.Original()(menu, unused, page);
}

void __cdecl AdjustDots(uintptr_t caller, int* arguments)
{
	if (caller - GetGameBaseAddress() != GameOffsets::kMenuPageDotsTrainingReturn)
		return;

	if (HoldsLiveMenu())
	{
		arguments[1] += g_extra.pageCount;

		if (g_extra.activeExtra >= 0)
			arguments[0] = GameOffsets::kTrainingMenuPageCount + g_extra.activeExtra;
	}

	const unsigned hidden = HiddenPages();
	arguments[0] -= TrainingMenuPages::HiddenBefore(arguments[0], hidden);
	arguments[1] -= TrainingMenuPages::HiddenBefore(arguments[1], hidden);
}

__declspec(naked) void HookedDots()
{
	__asm
	{
		push edx
		push ecx
		lea eax, [esp + 12]
		push eax
		push dword ptr [esp + 12]
		call AdjustDots
		add esp, 8
		pop ecx
		pop edx
		jmp dword ptr [g_dotsOriginal]
	}
}

bool HookDots()
{
	void* const target = reinterpret_cast<void*>(CodeSignatures::Address(GameOffsets::kFnMenuPageDots));

	return IsAddressInGameModule(reinterpret_cast<uintptr_t>(target)) &&
		HookManager::CreateAndEnableHook(target, reinterpret_cast<void*>(&HookedDots), &g_dotsOriginal,
			"MenuPageDots");
}

}

bool TrainingMenu::RegisterPage(IClient* client)
{
	if (client == nullptr)
		return false;

	for (int i = 0; i < g_clientCount; ++i)
	{
		if (g_clients[i] == client)
			return true;
	}

	if (g_clientCount >= kMaxExtraPages)
		return false;

	g_clients[g_clientCount++] = client;
	return true;
}

bool TrainingMenu::Install(IClient* client)
{
	if (!RegisterPage(client))
		return false;

	if (g_installed)
		return true;

	const bool hooked = g_updateHook.InstallRva(GameOffsets::kFnTrainingMenuUpdate, &HookedUpdate) &&
		g_pickerHook.InstallRva(GameOffsets::kFnTrainingMenuOpenPicker, &HookedOpenPicker) &&
		g_turnHook.InstallRva(GameOffsets::kFnTrainingMenuTurnPage, &HookedTurnPage) &&
		g_resetHook.InstallRva(GameOffsets::kFnTrainingMenuResetPage, &HookedResetPage) &&
		HookDots() &&
		g_buildHook.InstallRva(GameOffsets::kFnTrainingMenuBuild, &HookedBuild);

	if (!hooked)
	{
		LOG("TrainingMenu: %s", g_status);
		return false;
	}

	g_installed = true;
	sprintf_s(g_status, "waiting for the game to build its training menu");
	LOG("TrainingMenu: hooked, %s", g_status);
	return true;
}

void* TrainingMenu::LiveMenu()
{
	void* live = nullptr;

	if (g_lastUpdated == nullptr ||
		!TryReadMemory(&live, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kTrainingMenuInstance)),
			sizeof(live)))
		return nullptr;

	return live == g_lastUpdated && Intact(live) ? live : nullptr;
}

bool TrainingMenu::ReadChoice(void* menu, int id, int& value)
{
	__try
	{
		return menu != nullptr && ReadItem(menu, id, value);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool TrainingMenu::WriteChoice(void* menu, int id, int value)
{
	__try
	{
		return menu != nullptr && WriteItem(menu, id, value);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool TrainingMenu::PickRandomChoice(void* menu, int id, int& value)
{
	__try
	{
		return menu != nullptr && RandomItem(menu, id, value);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool TrainingMenu::ReadShownPage(void* menu, ShownPage& out)
{
	__try
	{
		return menu != nullptr && DescribePage(menu, out);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool TrainingMenu::ShowsNativeRows(void* menu)
{
	uint32_t shown = 0;

	return menu != nullptr && g_modal.load() == nullptr && g_extra.activeExtra < 0 &&
		TryReadDword(static_cast<const uint8_t*>(menu) + GameOffsets::kTrainingMenuWindowShown, shown) && shown != 0;
}

void TrainingMenu::OpenModal(IModal* modal)
{
	if (g_menu == nullptr || modal == nullptr)
		return;

	HoldWindow(g_menu);
	g_modal.store(modal);
}

bool TrainingMenu::CloseWithAction(int actionId)
{
	if (g_menu == nullptr)
		return false;

	const CloseFn close = GameFunction<CloseFn>(GameOffsets::kFnTrainingMenuClose);

	if (close == nullptr)
		return false;

	if (g_extra.activeExtra >= 0 && g_extra.activeExtra < g_extra.pageCount)
		g_extra.cursors[g_extra.activeExtra] = Field<int>(g_menu, GameOffsets::kTrainingMenuCursor);

	g_memory.lastExtra = g_extra.activeExtra;

	close(g_menu, nullptr, actionId);

	if (actionId == GameOffsets::kTrainingMenuActionLoadState)
		Field<int>(g_menu, GameOffsets::kTrainingMenuStateLoadFlag) = 1;

	return true;
}

void TrainingMenu::RequestReloadFromGlobals()
{
	g_reloadRequested.store(true);
}

int TrainingMenu::GetValue(int id)
{
	const MenuItem* const item = FindList(g_menu, id);

	return item == nullptr ? kNoValue : item->current;
}

bool TrainingMenu::SetValue(int id, int value)
{
	MenuItem* const item = FindList(g_menu, id);

	if (item == nullptr || value < 0 || value >= ChoiceCount(*item))
		return false;

	item->current = value;
	return true;
}

bool TrainingMenu::SetItemColour(int id, uint32_t colour)
{
	if (g_menu == nullptr)
		return false;

	MenuItem* const item = FindItem(g_menu, id);

	if (item == nullptr)
		return false;

	item->colour = colour;
	return true;
}

bool TrainingMenu::SetItemWord(int id, const char* word)
{
	if (g_menu == nullptr || word == nullptr)
		return false;

	MenuItem* const item = FindItem(g_menu, id);

	if (item == nullptr || item->word == nullptr)
		return false;

	const size_t nextLength = strlen(word);
	const size_t currentLength = strlen(item->word);

	if (nextLength > currentLength)
		return false;

	return TryWriteMemory(const_cast<char*>(item->word), word, nextLength + 1);
}

bool TrainingMenu::LabelItem(int id, const char* word, const char* info)
{
	MenuItem* const item = g_menu != nullptr && word != nullptr ? FindItem(g_menu, id) : nullptr;

	if (item == nullptr)
		return false;

	return Label(*item, word, info);
}

bool TrainingMenu::IsActive()
{
	const DWORD last = g_lastUpdate.load();

	return last != 0 && GetTickCount() - last < kActiveMs;
}

bool TrainingMenu::IsHeld()
{
	return g_modal.load() != nullptr && IsActive();
}

const char* TrainingMenu::StatusText()
{
	return g_status;
}
