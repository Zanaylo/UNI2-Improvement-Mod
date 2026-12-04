#include "Overlay/Windows/PaletteLibraryWindow.h"

#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Core/utils.h"
#include "Game/Audio/MusicAlbums.h"
#include "Game/Customize/BasePals.h"
#include "Game/Customize/StockPalettes.h"
#include "Game/Engine/GameState.h"
#include "Game/Tables/CharaTables.h"
#include "Overlay/Framework/WindowManager.h"
#include "Overlay/Widgets/ColourSlotCombo.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/PaletteCardFace.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Widgets/UiScale.h"
#include "Palette/ColourSlots.h"
#include "Palette/PaletteChoice.h"
#include "Palette/PaletteControl.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteManager.h"
#include "Palette/PaletteMemory.h"
#include "Palette/PaletteRemoval.h"
#include "Palette/PaletteSearch.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>

namespace {

constexpr float kScreenShare = 0.85f;
constexpr float kWidest = 1600.0f;
constexpr float kTallest = 950.0f;
constexpr float kSmallestWidth = 780.0f;
constexpr float kSmallestHeight = 480.0f;
constexpr float kCharListWidth = 250.0f;
constexpr float kCharThumbWidth = 56.0f;
constexpr float kCharThumbHeight = 42.0f;
constexpr float kMinTextWidth = 100.0f;
constexpr float kDetailsShare = 0.50f;
constexpr float kMinDetailsWidth = 340.0f;
constexpr float kMaxDetailsWidth = 540.0f;
constexpr float kSideBySideThreshold = 380.0f;
constexpr float kRenderMaxHeight = 250.0f;
constexpr float kFilterWidth = 200.0f;
constexpr float kPackFilterWidth = 170.0f;
constexpr float kOrderWidth = 155.0f;
constexpr float kRounding = 4.0f;
constexpr float kBadgePadding = 3.0f;
constexpr float kBadgeMargin = 2.0f;
constexpr float kWornBorder = 2.0f;

constexpr const char* kPaletteDragPayload = "UNI2_PALETTE_CARD";
constexpr const char* kDeletePopup = "###deletepalette";
constexpr const char* kAddToPackPopup = "##addtopack";
constexpr const char* kNewPackPopup = "###newlocalpack";
constexpr const char* kHelpPopup = "###palettehelp";
constexpr float kHelpWidth = 640.0f;
constexpr float kHelpHeight = 520.0f;
constexpr int kListedPicks = 12;

constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);

constexpr ImU32 kBadgeBackdrop = IM_COL32(0x19, 0x19, 0x19, 0xd2);
constexpr ImU32 kBadgeText = IM_COL32(0xff, 0xcc, 0x33, 255);
constexpr ImU32 kExtendedBadgeText = IM_COL32(0x6e, 0xe7, 0xb7, 255);
constexpr ImU32 kWornOutline = IM_COL32(0x66, 0xdd, 0x88, 255);
constexpr ImU32 kDropOutline = IM_COL32(0x34, 0xd3, 0x99, 255);
const ImVec4 kPlaceholderFill(0.18f, 0.18f, 0.22f, 1.0f);
const ImVec4 kPlayingAccent(0.43f, 0.91f, 0.72f, 1.0f);

struct DragPalettePayload
{
	int chara;
	char file[256];
};

const char* OrderLabel(ColourSlots::ExtendedOrder order)
{
	switch (order)
	{
	case ColourSlots::ExtendedOrder::NewestFirst:
		return Tr("Newest first");
	case ColourSlots::ExtendedOrder::ByName:
		return Tr("By name");
	case ColourSlots::ExtendedOrder::Custom:
		return Tr("Custom list");
	default:
		return Tr("Oldest first");
	}
}

float Half(float value)
{
	return value * 0.5f;
}

void ColourBadge(int colour, char* out, size_t size)
{
	if (colour < ColourSlots::kStockColours)
		sprintf_s(out, size, "%03d", colour + 1);
	else
		sprintf_s(out, size, "C%d", colour - ColourSlots::kStockColours + 1);
}

std::vector<PaletteCatalog::Folder> AllFolders()
{
	std::vector<PaletteCatalog::Folder> folders;

	for (int chara = 0; chara < CharaTables::GetCharaCount(); ++chara)
		folders.push_back({ chara, PaletteManager::GetCharaName(chara), PaletteLibrary::FolderFor(chara) });

	return folders;
}

void OpenPaletteEditor()
{
	WindowContainer* const container = WindowManager::GetInstance().GetContainer();
	IWindow* const editor = container != nullptr ? container->GetWindow(WindowType_Palette) : nullptr;

	if (editor != nullptr)
		editor->Open();
}

bool IsGreenFiller(const uint8_t* entry)
{
	return entry[0] == 0 && entry[1] == 255 && entry[2] == 0;
}

void MergeGreenFiller(uint8_t* target, const uint8_t* fallback)
{
	if (fallback == nullptr)
		return;

	for (int i = 1; i < PaletteFile::kColors; ++i)
	{
		uint8_t* const dst = target + i * 4;
		const uint8_t* const src = fallback + i * 4;

		if (IsGreenFiller(dst) && !IsGreenFiller(src) && src[3] != 0)
			memcpy(dst, src, 4);
	}
}

void ComposePreviewPalette(int chara, const PaletteCatalog::Palette& palette, bool doppel, uint8_t* out)
{
	const uint8_t* companion = nullptr;

	if (palette.companionColours.size() == PaletteFile::kBytes)
		companion = palette.companionColours.data();
	else if (StockPalettes::LoadCompanion(chara))
		companion = StockPalettes::GetCompanionRow(chara, 0);

	if (doppel && companion != nullptr)
	{
		memcpy(out, companion, PaletteFile::kBytes);
		MergeGreenFiller(out, palette.colours.data());
		return;
	}

	memcpy(out, palette.colours.data(), PaletteFile::kBytes);
	MergeGreenFiller(out, companion);
}

}

PaletteLibraryWindow::PaletteLibraryWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
	, m_scanJob("palette library")
{
}

void PaletteLibraryWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = (std::min)(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(kSmallestWidth, kSmallestHeight), ImVec2(FLT_MAX, FLT_MAX));
}

void PaletteLibraryWindow::OnClosed()
{
	m_wantsScan = false;
	m_scanStarted = false;

	m_thumbnails.Release();
	m_charaArt.Release();
	m_preview.Release();
	m_online.Release();
	m_packPublisher.Release();
	m_previewChara = -1;
	m_previewFrame = 0;

	m_selectedCharacter = nullptr;
	m_selected = nullptr;
	m_picks.Clear();

	m_characters.clear();
	m_characters.shrink_to_fit();
	m_matches.clear();
	m_matches.shrink_to_fit();
}

void PaletteLibraryWindow::StartScan()
{
	std::vector<PaletteCatalog::Folder> folders = AllFolders();

	m_wantsScan = true;

	m_scanStarted = m_scanJob.Start([this, folders = std::move(folders)]()
	{
		std::vector<PaletteCatalog::Character> characters = PaletteCatalog::Read(folders);

		if (!m_wantsScan)
			return false;

		m_scanned = std::move(characters);
		return true;
	});
}

void PaletteLibraryWindow::TakeScan()
{
	if (!m_scanJob.ConsumeFinished())
		return;

	m_thumbnails.ForgetPalettes();

	m_characters = std::move(m_scanned);
	m_scanned.clear();

	SortAllCharacters();
	EnsureActiveCharacter();
}

void PaletteLibraryWindow::SortCharacter(PaletteCatalog::Character& character)
{
	const ColourSlots::ExtendedOrder mode = ColourSlots::GetExtendedOrder();
	const int chara = character.chara;

	std::stable_sort(character.palettes.begin(), character.palettes.end(),
		[chara, mode](const PaletteCatalog::Palette& a, const PaletteCatalog::Palette& b)
	{
		if (mode == ColourSlots::ExtendedOrder::Custom)
		{
			const int rankA = ColourSlots::CustomOrderRank(chara, a.file.c_str());
			const int rankB = ColourSlots::CustomOrderRank(chara, b.file.c_str());

			if (rankA != rankB)
			{
				if (rankA < 0)
					return false;
				if (rankB < 0)
					return true;
				return rankA < rankB;
			}
		}

		if (mode == ColourSlots::ExtendedOrder::ByName)
			return _stricmp(a.file.c_str(), b.file.c_str()) < 0;

		if (a.created != b.created)
		{
			return mode == ColourSlots::ExtendedOrder::NewestFirst
				? a.created > b.created
				: a.created < b.created;
		}

		return _stricmp(a.file.c_str(), b.file.c_str()) < 0;
	});
}

void PaletteLibraryWindow::SortAllCharacters()
{
	for (PaletteCatalog::Character& character : m_characters)
		SortCharacter(character);

	FindSelected();
}

void PaletteLibraryWindow::ApplyPendingMove()
{
	if (m_pendingMoveChara < 0 || m_pendingMoveFrom.empty() || m_pendingMoveTo.empty())
		return;

	const int chara = m_pendingMoveChara;
	const std::string fromFile = std::move(m_pendingMoveFrom);
	const std::string toFile = std::move(m_pendingMoveTo);

	m_pendingMoveChara = -1;
	m_pendingMoveFrom.clear();
	m_pendingMoveTo.clear();

	for (PaletteCatalog::Character& character : m_characters)
	{
		if (character.chara != chara)
			continue;

		int fromIndex = -1;
		int toIndex = -1;

		for (int i = 0; i < static_cast<int>(character.palettes.size()); ++i)
		{
			if (_stricmp(character.palettes[i].file.c_str(), fromFile.c_str()) == 0)
				fromIndex = i;
			if (_stricmp(character.palettes[i].file.c_str(), toFile.c_str()) == 0)
				toIndex = i;
		}

		if (fromIndex < 0 || toIndex < 0 || fromIndex == toIndex)
			return;

		PaletteCatalog::Palette moved = std::move(character.palettes[fromIndex]);
		character.palettes.erase(character.palettes.begin() + fromIndex);
		character.palettes.insert(character.palettes.begin() + toIndex, std::move(moved));

		std::vector<std::string> customFiles;
		customFiles.reserve(character.palettes.size());

		for (const PaletteCatalog::Palette& palette : character.palettes)
			customFiles.push_back(palette.file);

		ColourSlots::SetCustomOrder(chara, customFiles);
		ColourSlots::SetExtendedOrder(ColourSlots::ExtendedOrder::Custom);
		SortAllCharacters();
		return;
	}
}

void PaletteLibraryWindow::EnsureActiveCharacter()
{
	if (m_characters.empty())
	{
		m_activeChara = -1;
		return;
	}

	const PaletteCatalog::Character* const current = ActiveCharacter();

	if (current != nullptr && CountMatches(*current) > 0)
		return;

	for (int player = 0; player < kPlayers; ++player)
	{
		if (m_wornChara[player] < 0)
			continue;

		for (const PaletteCatalog::Character& character : m_characters)
		{
			if (character.chara == m_wornChara[player] && CountMatches(character) > 0)
			{
				m_activeChara = character.chara;
				return;
			}
		}
	}

	for (const PaletteCatalog::Character& character : m_characters)
	{
		if (CountMatches(character) > 0)
		{
			m_activeChara = character.chara;
			return;
		}
	}

	m_activeChara = -1;
}

void PaletteLibraryWindow::FindSelected()
{
	m_selectedCharacter = nullptr;
	m_selected = nullptr;

	for (const PaletteCatalog::Character& character : m_characters)
	{
		if (character.chara != m_selectedChara)
			continue;

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (palette.file != m_selectedFile)
				continue;

			m_selectedCharacter = &character;
			m_selected = &palette;
			return;
		}
	}
}

void PaletteLibraryWindow::ReadWorn()
{
	for (int player = 0; player < kPlayers; ++player)
	{
		m_wornChara[player] = PaletteMemory::GetCharaNumber(player);
		m_wornFile[player] = PaletteChoice::WornFile(player);
	}
}

bool PaletteLibraryWindow::IsWorn(int chara, const char* file) const
{
	for (int player = 0; player < kPlayers; ++player)
	{
		if (m_wornChara[player] == chara && _stricmp(m_wornFile[player], file) == 0)
			return true;
	}

	return false;
}

const PaletteCatalog::Character* PaletteLibraryWindow::ActiveCharacter() const
{
	for (const PaletteCatalog::Character& character : m_characters)
	{
		if (character.chara == m_activeChara)
			return &character;
	}

	return nullptr;
}

bool PaletteLibraryWindow::MatchesFilters(const PaletteCatalog::Character& character,
	const PaletteCatalog::Palette& palette) const
{
	if (m_activePack >= 0 && !PaletteLocalPacks::Contains(m_activePack, character.chara, palette.file))
		return false;

	if (m_filter[0] == '\0')
		return true;

	return PaletteSearch::Matches(character.name.c_str(), m_filter) ||
		PaletteSearch::Matches(palette.title.c_str(), m_filter);
}

int PaletteLibraryWindow::CountMatches(const PaletteCatalog::Character& character) const
{
	int count = 0;

	for (const PaletteCatalog::Palette& palette : character.palettes)
	{
		if (MatchesFilters(character, palette))
			++count;
	}

	return count;
}

void PaletteLibraryWindow::CollectMatches(const PaletteCatalog::Character& character)
{
	m_matches.clear();

	for (const PaletteCatalog::Palette& palette : character.palettes)
	{
		if (MatchesFilters(character, palette))
			m_matches.push_back(&palette);
	}
}

std::vector<PaletteLocalPacks::Item> PaletteLibraryWindow::CurrentPackTargets() const
{
	std::vector<PaletteLocalPacks::Item> targets;

	if (m_picks.Count() > 1 && m_picksChara >= 0)
	{
		for (const PaletteCatalog::Character& character : m_characters)
		{
			if (character.chara != m_picksChara)
				continue;

			for (const PaletteCatalog::Palette& palette : character.palettes)
			{
				if (m_picks.Contains(palette.file))
					targets.push_back({ character.chara, palette.file });
			}

			return targets;
		}
	}

	if (m_selected != nullptr && m_selectedCharacter != nullptr)
		targets.push_back({ m_selectedCharacter->chara, m_selected->file });

	return targets;
}

void PaletteLibraryWindow::Draw()
{
	if (m_online.TakeLibraryChange())
	{
		PaletteLibrary::Forget();
		m_scanStarted = false;
	}

	if (!m_scanStarted && !m_scanJob.IsBusy())
		StartScan();

	if (m_activePack >= PaletteLocalPacks::Count())
		m_activePack = -1;

	TakeScan();
	ReadWorn();
	EnsureActiveCharacter();

	if (!ImGui::BeginTabBar("##palettelibrary"))
		return;

	if (ImGui::BeginTabItem(TrLabel("My palettes")))
	{
		DrawLocalTab();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Online")))
	{
		m_online.Draw(m_wornChara[0] >= 0 ? m_wornChara[0] : m_activeChara, m_characters);
		ImGui::EndTabItem();
	}

	if (ImGui::TabItemButton(TrLabel("Help"), ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip))
		m_openHelp = true;

	ImGui::EndTabBar();
	DrawHelpPopup();
}

void PaletteLibraryWindow::DrawHelpPopup()
{
	if (m_openHelp)
	{
		ImGui::OpenPopup(kHelpPopup);
		m_openHelp = false;
	}

	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * 0.85f, Ui::Scaled(kHelpWidth));
	const float height = (std::min)(screen.y * 0.85f, Ui::Scaled(kHelpHeight));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

	const std::string title = std::string(Tr("Palette library help")) + kHelpPopup;
	bool open = true;

	if (!ImGui::BeginPopupModal(title.c_str(), &open, 0))
		return;

	const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;

	if (ImGui::BeginChild("##palettehelpbody", ImVec2(0.0f, -footerHeight), ImGuiChildFlags_None))
	{
		ImGui::SeparatorText(Tr("My palettes"));
		UiText::Muted("%s", Tr("Pick a character on the left to view its saved .pal files. Click a card to preview it, "
			"wear it on P1 or P2, or assign it to a colour slot."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Hold Shift or Ctrl while clicking cards to select several palettes at once. "
			"Right-click a card for quick actions, or drag cards to reorder them when using Custom list."));

		ImGui::Spacing();
		ImGui::SeparatorText(Tr("Local packs"));
		UiText::Muted("%s", Tr("Use the pack filter in the toolbar to show only palettes from a saved pack. "
			"Click Add to pack or right-click a card to add or remove palettes from your local packs."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Online packs you download are also saved as local packs automatically."));

		ImGui::Spacing();
		ImGui::SeparatorText(Tr("Publishing"));
		UiText::Muted("%s", Tr("Publish online shares the selected palette(s) individually in the Online tab."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Publishing a palette someone else made? Put the original author in Credits when you publish."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Publish a pack... opens the pack builder. Load a saved local pack or choose individual "
			"palettes across characters, save the selection locally if needed, and publish up to 500 palettes together."));

		ImGui::Spacing();
		ImGui::SeparatorText(Tr("Online library"));
		UiText::Muted("%s", Tr("Browse Newest, Popular, Popular, all characters, Packs, or Me. "
			"Me lists every palette you have uploaded across all characters; click a character on the left to filter, "
			"or All characters to show them all again."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Inside a pack, click any palette card and press Download to save only that colour, "
			"or press Download pack to save the entire pack."));
		ImGui::Spacing();
		UiText::Muted("%s", Tr("Only the uploader and admins can update or delete an online palette or pack. "
			"Deleting a palette refunds its daily upload slot."));
	}

	ImGui::EndChild();
	ImGui::Separator();

	if (ImGui::Button(TrLabel("Open palettes folder")))
		ShellOpen::Open(GetModPalettePath());

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Close")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void PaletteLibraryWindow::DrawLocalTab()
{
	m_thumbnails.BeginFrame();
	m_charaArt.BeginFrame();

	DrawToolbar();
	ImGui::Spacing();

	const float height = ImGui::GetContentRegionAvail().y;

	DrawCharacterList(Ui::Scaled(kCharListWidth), height);
	ImGui::SameLine();
	DrawRightPane(height);

	ApplyPendingMove();
	DrawDeleteConfirm();
	DrawAddToPackPopup();
	DrawNewPackPopup();
}

void PaletteLibraryWindow::DrawDeleteConfirm()
{
	if (m_deleteRequested)
	{
		ImGui::OpenPopup(kDeletePopup);
		m_deleteRequested = false;
		m_deleteFailed = false;
	}

	const std::string title = std::string(Tr("Delete palette")) + kDeletePopup;

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::TextUnformatted(TrFormat("Delete \"%s\"? It goes to the Recycle Bin.", m_deleteTitle.c_str()).c_str());

	if (m_deleteFailed)
		UiText::Warn("%s", Tr("The palette could not be moved to the Recycle Bin."));

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Delete")))
		ConfirmDelete();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void PaletteLibraryWindow::ConfirmDelete()
{
	if (!PaletteRemoval::Remove(m_deleteChara, m_deleteFile))
	{
		m_deleteFailed = true;
		return;
	}

	if (m_selectedChara == m_deleteChara && _stricmp(m_selectedFile.c_str(), m_deleteFile.c_str()) == 0)
	{
		m_selectedFile.clear();
		m_selected = nullptr;
		m_selectedCharacter = nullptr;
	}

	m_picks.Remove(m_deleteFile);
	PaletteLocalPacks::RemoveFileFromAll(m_deleteChara, m_deleteFile);
	PaletteLibrary::Forget();
	m_scanStarted = false;
	ImGui::CloseCurrentPopup();
}

void PaletteLibraryWindow::PickCard(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette,
	int index, bool shift, bool ctrl)
{
	if (m_picksChara != character.chara)
	{
		m_picks.Clear();
		m_picksChara = character.chara;
	}

	std::vector<std::string> order;
	order.reserve(m_matches.size());

	for (const PaletteCatalog::Palette* match : m_matches)
		order.push_back(match->file);

	m_picks.Click(order, index, shift, ctrl);

	m_selectedChara = character.chara;
	m_selectedFile = palette.file;
	m_selectedCharacter = &character;
	m_selected = &palette;
}

bool PaletteLibraryWindow::IsPicked(int chara, const std::string& file) const
{
	return m_picksChara == chara && m_picks.Contains(file);
}

void PaletteLibraryWindow::DrawPickedDetails(const PaletteCatalog::Character& character)
{
	std::vector<OnlinePalettesView::LocalPalette> picked;

	for (const PaletteCatalog::Palette& palette : character.palettes)
	{
		if (m_picks.Contains(palette.file))
			picked.push_back({ palette.file, palette.title, palette.info.creator });
	}

	ImGui::TextDisabled("%s", character.name.c_str());
	ImGui::TextUnformatted(TrFormat("%d palettes selected", static_cast<int>(picked.size())).c_str());
	ImGui::TextDisabled("%s", Tr("Ctrl+click adds or removes one. Shift+click selects a range."));
	ImGui::Spacing();

	const int listed = (std::min)(static_cast<int>(picked.size()), kListedPicks);

	for (int i = 0; i < listed; ++i)
		ImGui::BulletText("%s", picked[i].title.c_str());

	if (static_cast<int>(picked.size()) > listed)
		ImGui::TextDisabled("%s", TrFormat("and %d more", static_cast<int>(picked.size()) - listed).c_str());

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Add to pack")))
		m_openAddToPack = true;

	ImGui::Spacing();
	m_online.DrawPublishButton(character.chara, picked);
}

void PaletteLibraryWindow::DrawToolbar()
{
	Ui::SetItemWidth(kFilterWidth);
	ImGui::InputTextWithHint("##filter", Tr("Search palettes or characters"), m_filter, sizeof(m_filter));

	ImGui::SameLine();
	DrawPackControls();

	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(Tr("EX order"));

	ImGui::SameLine();
	Ui::SetItemWidth(kOrderWidth);

	const ColourSlots::ExtendedOrder currentOrder = ColourSlots::GetExtendedOrder();

	if (ImGui::BeginCombo("##ex-order", OrderLabel(currentOrder)))
	{
		constexpr ColourSlots::ExtendedOrder kOrders[] = {
			ColourSlots::ExtendedOrder::OldestFirst,
			ColourSlots::ExtendedOrder::NewestFirst,
			ColourSlots::ExtendedOrder::ByName,
			ColourSlots::ExtendedOrder::Custom,
		};

		for (ColourSlots::ExtendedOrder option : kOrders)
		{
			const bool selected = option == currentOrder;

			if (ImGui::Selectable(OrderLabel(option), selected))
			{
				ColourSlots::SetExtendedOrder(option);
				SortAllCharacters();
			}

			if (selected)
				ImGui::SetItemDefaultFocus();
		}

		ImGui::EndCombo();
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", Tr("Order of extended (EX) palettes on character select.\n"
			"Drag any palette card onto another to arrange them in a custom list."));
	}

	ImGui::SameLine();

	ImGui::BeginDisabled(m_scanJob.IsBusy());

	if (ImGui::Button(TrLabel("Rescan")))
	{
		PaletteLibrary::Forget();
		StartScan();
	}

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", Tr("Reads the palettes folder again, for palettes added while the game runs."));

	ImGui::SameLine();
	m_packPublisher.DrawButton(m_characters, m_thumbnails, m_charaArt, m_activePack);
}

void PaletteLibraryWindow::DrawPackControls()
{
	const PaletteLocalPacks::Pack* const active = PaletteLocalPacks::At(m_activePack);
	const std::string preview = active != nullptr
		? active->name + " (" + std::to_string(PaletteLocalPacks::CountExisting(m_activePack, m_characters)) + ")"
		: std::string(Tr("All packs"));

	Ui::SetItemWidth(kPackFilterWidth);

	if (ImGui::BeginCombo("##localpackfilter", preview.c_str()))
	{
		if (ImGui::Selectable(Tr("All packs"), m_activePack < 0))
		{
			m_activePack = -1;
			m_picks.Clear();
		}

		for (int i = 0; i < PaletteLocalPacks::Count(); ++i)
		{
			const PaletteLocalPacks::Pack* const pack = PaletteLocalPacks::At(i);
			const std::string label = pack->name + " (" +
				std::to_string(PaletteLocalPacks::CountExisting(i, m_characters)) + ")";
			const bool selected = i == m_activePack;

			ImGui::PushID(i);

			if (ImGui::Selectable(label.c_str(), selected))
			{
				m_activePack = i;
				m_picks.Clear();
			}

			if (selected)
				ImGui::SetItemDefaultFocus();

			ImGui::PopID();
		}

		ImGui::Separator();

		if (ImGui::Selectable(Tr("New pack...")))
		{
			m_newPackName[0] = '\0';
			m_openNewPack = true;
		}

		if (m_activePack >= 0 && ImGui::Selectable(Tr("Delete current pack")))
		{
			PaletteLocalPacks::RemovePack(m_activePack);
			m_activePack = -1;
			m_picks.Clear();
		}

		ImGui::EndCombo();
	}

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", Tr("Filters your palettes by a saved local pack."));

	ImGui::SameLine();

	const bool hasTargets = !CurrentPackTargets().empty();
	ImGui::BeginDisabled(!hasTargets);

	if (ImGui::Button(TrLabel("Add to pack")))
		m_openAddToPack = true;

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Adds or removes the selected palette(s) from your local packs."));
}

void PaletteLibraryWindow::DrawAddToPackPopup()
{
	if (m_openAddToPack)
	{
		m_newPackName[0] = '\0';
		ImGui::OpenPopup(kAddToPackPopup);
		m_openAddToPack = false;
	}

	if (!ImGui::BeginPopup(kAddToPackPopup))
		return;

	const std::vector<PaletteLocalPacks::Item> targets = CurrentPackTargets();

	if (targets.empty())
	{
		ImGui::TextDisabled("%s", Tr("Pick a palette first."));
		ImGui::EndPopup();
		return;
	}

	const int total = static_cast<int>(targets.size());
	ImGui::TextDisabled("%s", total == 1
		? Tr("Add this palette to a pack")
		: TrFormat("Add %d palettes to a pack", total).c_str());
	ImGui::Separator();

	if (PaletteLocalPacks::Count() == 0)
	{
		ImGui::TextDisabled("%s", Tr("No local packs yet."));
	}
	else
	{
		for (int i = 0; i < PaletteLocalPacks::Count(); ++i)
		{
			const PaletteLocalPacks::Pack* const pack = PaletteLocalPacks::At(i);
			int present = 0;

			for (const PaletteLocalPacks::Item& item : targets)
			{
				if (PaletteLocalPacks::Contains(i, item.chara, item.file))
					++present;
			}

			const bool allIn = present == total;
			const bool mixed = present > 0 && present < total;

			ImGui::PushID(i);

			if (mixed)
				ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);

			bool checked = allIn;
			const std::string label = pack->name + " (" +
				std::to_string(PaletteLocalPacks::CountExisting(i, m_characters)) + ")";

			if (ImGui::Checkbox(label.c_str(), &checked))
			{
				if (checked)
					PaletteLocalPacks::AddItems(i, targets);
				else
					PaletteLocalPacks::RemoveItems(i, targets);
			}

			if (mixed)
				ImGui::PopItemFlag();

			ImGui::PopID();
		}
	}

	ImGui::Separator();
	Ui::SetItemWidth(170.0f);
	const bool enter = ImGui::InputTextWithHint("##newpackinline", Tr("New pack name"), m_newPackName,
		sizeof(m_newPackName), ImGuiInputTextFlags_EnterReturnsTrue);

	ImGui::SameLine();
	ImGui::BeginDisabled(m_newPackName[0] == '\0');

	if (ImGui::Button(TrLabel("Create")) || (enter && m_newPackName[0] != '\0'))
	{
		const int created = PaletteLocalPacks::CreateOrGet(m_newPackName);

		if (created >= 0)
			PaletteLocalPacks::AddItems(created, targets);

		m_newPackName[0] = '\0';
	}

	ImGui::EndDisabled();
	ImGui::EndPopup();
}

void PaletteLibraryWindow::DrawNewPackPopup()
{
	if (m_openNewPack)
	{
		ImGui::OpenPopup(kNewPackPopup);
		m_openNewPack = false;
	}

	const std::string title = std::string(Tr("New pack")) + kNewPackPopup;

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::TextUnformatted(Tr("Pack name"));
	Ui::SetItemWidth(260.0f);
	const bool enter = ImGui::InputText("##newpackmodal", m_newPackName, sizeof(m_newPackName),
		ImGuiInputTextFlags_EnterReturnsTrue);

	ImGui::Spacing();
	ImGui::BeginDisabled(m_newPackName[0] == '\0');

	if (ImGui::Button(TrLabel("Create")) || (enter && m_newPackName[0] != '\0'))
	{
		const int created = PaletteLocalPacks::CreateOrGet(m_newPackName);

		if (created >= 0)
			m_activePack = created;

		m_newPackName[0] = '\0';
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void PaletteLibraryWindow::DrawCharacterList(float width, float height)
{
	if (ImGui::BeginChild("##palchars", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		if (m_characters.empty())
		{
			ImGui::TextWrapped("%s", m_scanJob.IsBusy()
				? Tr("Reading the palettes folder...")
				: Tr("No palettes yet. Save one in the editor, or put .pal files in UNI2-IM\\Palettes\\<character>."));
		}
		else
		{
			const ImGuiStyle& style = ImGui::GetStyle();
			const float thumb = Ui::Scaled(kCharThumbWidth);
			const float textWidth = (std::max)(Ui::Scaled(kMinTextWidth),
				ImGui::GetContentRegionAvail().x - thumb - style.ItemSpacing.x);

			bool anyShown = false;

			for (const PaletteCatalog::Character& character : m_characters)
			{
				const int matching = CountMatches(character);

				if (matching > 0)
				{
					DrawCharacterRow(character, matching, textWidth);
					anyShown = true;
				}
			}

			if (!anyShown)
				ImGui::TextWrapped("%s", Tr("No palettes match the current filter."));
		}
	}

	ImGui::EndChild();
}

void PaletteLibraryWindow::DrawCharacterThumb(const PaletteCatalog::Character& character, const ImVec2& box)
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + box.x, corner.y + box.y);
	const float rounding = Ui::Scaled(kRounding);
	ImDrawList* const draw = ImGui::GetWindowDrawList();

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, rounding);

	if (m_charaArt.Draw(draw, character.chara, corner, box, false))
	{
		draw->AddRect(corner, bottomRight, ImGui::GetColorU32(ModStyle::kCardEdge), rounding);
		ImGui::Dummy(box);
		return;
	}

	draw->AddRectFilled(corner, bottomRight, ImGui::GetColorU32(kPlaceholderFill), rounding);

	const std::string initials = MusicAlbums::Initials(character.name);
	const ImVec2 size = ImGui::CalcTextSize(initials.c_str());
	draw->AddText(ImVec2(corner.x + Half(box.x - size.x), corner.y + Half(box.y - size.y)),
		ImGui::GetColorU32(ImGuiCol_TextDisabled), initials.c_str());
	ImGui::Dummy(box);
}

void PaletteLibraryWindow::DrawCharacterRow(const PaletteCatalog::Character& character, int matchingCount, float textWidth)
{
	const ImVec2 thumb = Ui::Scaled(kCharThumbWidth, kCharThumbHeight);
	const bool selected = character.chara == m_activeChara;
	const bool playingP1 = m_wornChara[0] == character.chara;
	const bool playingP2 = m_wornChara[1] == character.chara;

	ImGui::PushID(character.chara);

	if (ListRow::Begin(selected, thumb.y))
	{
		m_activeChara = character.chara;
		m_picks.Clear();

		if (m_selectedChara != character.chara && !character.palettes.empty())
		{
			m_selectedChara = character.chara;
			m_selectedFile = character.palettes.front().file;
			FindSelected();
		}
	}

	DrawCharacterThumb(character, thumb);
	ImGui::SameLine();

	ImGui::BeginGroup();

	if (playingP1 || playingP2)
		ImGui::PushStyleColor(ImGuiCol_Text, kPlayingAccent);

	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWidth);
	ImGui::TextUnformatted(character.name.c_str());
	ImGui::PopTextWrapPos();

	if (playingP1 || playingP2)
		ImGui::PopStyleColor();

	const int total = static_cast<int>(character.palettes.size());
	const std::string detail = matchingCount == total
		? TrFormat("%d palette(s)", total)
		: TrFormat("%d of %d", matchingCount, total);

	if (playingP1 && playingP2)
		ImGui::TextDisabled("%s - P1/P2", detail.c_str());
	else if (playingP1)
		ImGui::TextDisabled("%s - P1", detail.c_str());
	else if (playingP2)
		ImGui::TextDisabled("%s - P2", detail.c_str());
	else
		ImGui::TextDisabled("%s", detail.c_str());

	ImGui::EndGroup();
	ImGui::PopID();
}

void PaletteLibraryWindow::DrawRightPane(float height)
{
	const float avail = ImGui::GetContentRegionAvail().x;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float detailsWidth = (std::min)(Ui::Scaled(kMaxDetailsWidth),
		(std::max)(Ui::Scaled(kMinDetailsWidth), avail * kDetailsShare));
	const float cardsWidth = (std::max)(Ui::Scaled(PaletteCardFace::kCardWidth + 24.0f), avail - detailsWidth - spacing);

	if (ImGui::BeginChild("##palcards", ImVec2(cardsWidth, height), ImGuiChildFlags_Borders))
	{
		const PaletteCatalog::Character* const active = ActiveCharacter();

		if (active == nullptr)
		{
			ImGui::TextDisabled("%s", m_activePack >= 0
				? Tr("This pack has no palettes yet. Use Add to pack to add some.")
				: Tr("Pick a character on the left."));
		}
		else
		{
			CollectMatches(*active);

			const bool selectedVisible = m_selected != nullptr && m_selectedChara == active->chara &&
				std::find(m_matches.begin(), m_matches.end(), m_selected) != m_matches.end();

			if (!selectedVisible && !m_matches.empty())
			{
				m_selectedChara = active->chara;
				m_selectedFile = m_matches.front()->file;
				m_selectedCharacter = active;
				m_selected = m_matches.front();
			}

			ImGui::TextUnformatted(active->name.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("(%d)", static_cast<int>(m_matches.size()));
			ImGui::Separator();

			ImGui::PushID(active->chara);
			DrawCards(*active);
			ImGui::PopID();
		}
	}

	ImGui::EndChild();
	ImGui::SameLine();

	if (ImGui::BeginChild("##paldetails", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
		DrawDetails();

	ImGui::EndChild();
}

void PaletteLibraryWindow::DrawCards(const PaletteCatalog::Character& character)
{
	const ImGuiStyle& style = ImGui::GetStyle();

	const ImVec2 cell = PaletteCardFace::CellSize();
	const float width = cell.x;
	const float height = cell.y;

	const float available = ImGui::GetContentRegionAvail().x;
	const int fits = static_cast<int>((available + style.ItemSpacing.x) / (width + style.ItemSpacing.x));
	const int columns = fits > 0 ? fits : 1;
	const int count = static_cast<int>(m_matches.size());

	for (int first = 0; first < count; first += columns)
	{
		const ImVec2 start = ImGui::GetCursorScreenPos();

		if (!ImGui::IsRectVisible(start, ImVec2(start.x + available, start.y + height)))
		{
			ImGui::Dummy(ImVec2(1.0f, height));
			continue;
		}

		DrawRow(character, first, first + columns < count ? first + columns : count, cell);
	}
}

void PaletteLibraryWindow::DrawRow(const PaletteCatalog::Character& character, int first, int end, const ImVec2& cell)
{
	for (int index = first; index < end; ++index)
	{
		if (index > first)
			ImGui::SameLine();

		ImGui::PushID(index);
		DrawCard(character, *m_matches[index], cell, index);
		ImGui::PopID();
	}
}

void PaletteLibraryWindow::DrawCard(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette,
	const ImVec2& cell, int index)
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 end(corner.x + cell.x, corner.y + cell.y);
	const ImGuiIO& io = ImGui::GetIO();

	if (ImGui::InvisibleButton("card", cell))
		PickCard(character, palette, index, io.KeyShift, io.KeyCtrl);

	if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
	{
		if (!IsPicked(character.chara, palette.file))
			PickCard(character, palette, index, false, false);

		ImGui::OpenPopup(ListRow::kMenu);
	}

	DrawCardMenu(character, palette);

	bool dropHighlight = false;

	if (ImGui::BeginDragDropSource())
	{
		DragPalettePayload payload = {};
		payload.chara = character.chara;
		strncpy_s(payload.file, palette.file.c_str(), _TRUNCATE);

		ImGui::SetDragDropPayload(kPaletteDragPayload, &payload, sizeof(payload));
		ImGui::TextUnformatted(palette.title.c_str());
		ImGui::EndDragDropSource();
	}

	if (ImGui::BeginDragDropTarget())
	{
		const ImGuiPayload* const peek = ImGui::GetDragDropPayload();

		if (peek != nullptr && peek->IsDataType(kPaletteDragPayload) && peek->DataSize == sizeof(DragPalettePayload))
		{
			const auto* const incoming = static_cast<const DragPalettePayload*>(peek->Data);

			if (incoming->chara == character.chara && _stricmp(incoming->file, palette.file.c_str()) != 0)
			{
				dropHighlight = true;

				if (ImGui::AcceptDragDropPayload(kPaletteDragPayload) != nullptr)
				{
					m_pendingMoveChara = character.chara;
					m_pendingMoveFrom = incoming->file;
					m_pendingMoveTo = palette.file;
				}
			}
		}

		ImGui::EndDragDropTarget();
	}

	const bool hovered = ImGui::IsItemHovered();
	const bool selected = m_selected == &palette || (m_picks.Count() > 1 && IsPicked(character.chara, palette.file));

	if (hovered && ImGui::GetDragDropPayload() == nullptr)
	{
		ImGui::BeginTooltip();
		ImGui::TextUnformatted(palette.title.c_str());
		ImGui::TextDisabled("%s", Tr("Drag to reorder EX slots"));
		ImGui::TextDisabled("%s", Tr("Ctrl+click or Shift+click to select several"));
		ImGui::EndTooltip();
	}

	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImGuiCol highlight = selected ? ImGuiCol_Header
		: hovered ? ImGuiCol_HeaderHovered : PaletteCardFace::kNoHighlight;

	const PaletteCardFace::Picture picture = PaletteCardFace::Draw(draw, m_thumbnails, character.chara,
		palette.colours.data(), palette.title.c_str(), corner, cell, highlight);

	if (dropHighlight)
		draw->AddRect(corner, end, kDropOutline, kRounding, kWornBorder);

	if (IsWorn(character.chara, palette.file.c_str()))
		draw->AddRect(picture.corner, picture.end, kWornOutline, 0.0f, kWornBorder);

	DrawBadge(draw, character.chara, palette.file.c_str(), picture.corner, picture.side);
}

void PaletteLibraryWindow::DrawCardMenu(const PaletteCatalog::Character& character,
	const PaletteCatalog::Palette& palette)
{
	if (!ImGui::BeginPopup(ListRow::kMenu))
		return;

	bool any = false;

	if (GameState::AllowsPalettes())
	{
		for (int player = 0; player < kPlayers; ++player)
		{
			if (m_wornChara[player] != character.chara)
				continue;

			any = true;
			const bool canEdit = PaletteControl::CanEdit(player);
			char label[48] = {};

			sprintf_s(label, Tr("Wear on P%d"), player + 1);
			if (ImGui::MenuItem(label, nullptr, false, canEdit))
				PaletteChoice::Wear(player, palette.file.c_str());

			sprintf_s(label, Tr("Edit on P%d"), player + 1);
			if (ImGui::MenuItem(label, nullptr, false, canEdit) && PaletteChoice::Wear(player, palette.file.c_str()))
				OpenPaletteEditor();
		}
	}

	if (!any)
		ImGui::MenuItem(Tr("This character is not in the match."), nullptr, false, false);

	ImGui::Separator();

	if (ImGui::MenuItem(Tr("Add to pack...")))
		m_openAddToPack = true;

	if (m_activePack >= 0 && ImGui::MenuItem(Tr("Remove from pack")))
		PaletteLocalPacks::RemoveItems(m_activePack, CurrentPackTargets());

	ImGui::Separator();

	if (ImGui::MenuItem(Tr("Delete palette...")))
	{
		m_deleteChara = character.chara;
		m_deleteFile = palette.file;
		m_deleteTitle = palette.title;
		m_deleteRequested = true;
	}

	ImGui::EndPopup();
}

void PaletteLibraryWindow::DrawBadge(ImDrawList* draw, int chara, const char* file, const ImVec2& corner, float width) const
{
	const int colour = ColourSlots::ColourOf(chara, file);

	char text[12] = {};
	ImU32 textColor = kBadgeText;

	if (colour != ColourSlots::kNoColour)
	{
		ColourBadge(colour, text, sizeof(text));
	}
	else
	{
		const int extended = ColourSlots::ExtendedOf(chara, file);

		if (extended == ColourSlots::kNoExtended)
			return;

		sprintf_s(text, sizeof(text), "EX%d", extended);
		textColor = kExtendedBadgeText;
	}

	const ImVec2 size = ImGui::CalcTextSize(text);
	const ImVec2 start(corner.x + width - size.x - kBadgePadding * 2.0f - kBadgeMargin, corner.y + kBadgeMargin);
	const ImVec2 end(start.x + size.x + kBadgePadding * 2.0f, start.y + size.y);

	draw->AddRectFilled(start, end, kBadgeBackdrop, kRounding);
	draw->AddText(ImVec2(start.x + kBadgePadding, start.y), textColor, text);
}

void PaletteLibraryWindow::DrawPosePicker(int chara)
{
	if (m_previewChara != chara)
	{
		m_previewChara = chara;
		m_previewFrame = 0;
	}

	const int count = m_preview.GetFrameCount(chara);

	if (m_previewFrame >= count)
		m_previewFrame = 0;

	if (count <= 1)
		return;

	char label[24] = {};
	sprintf_s(label, "Pose %d/%d", m_previewFrame + 1, count);

	Ui::SetItemWidth(110.0f);

	if (ImGui::BeginCombo("##palpose", label))
	{
		for (int frame = 0; frame < count; ++frame)
		{
			char entry[24] = {};
			sprintf_s(entry, "Pose %d", frame + 1);

			const bool selected = frame == m_previewFrame;
			ImGui::PushID(frame);

			if (ImGui::Selectable(entry, selected))
				m_previewFrame = frame;

			ComboNav::KeepSelectedInView(selected);
			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	const int steps = ComboNav::WheelSteps();

	if (steps != 0)
	{
		const int target = m_previewFrame + steps;

		if (target >= 0 && target < count)
			m_previewFrame = target;
	}
}

void PaletteLibraryWindow::DrawPreviews(const PaletteCatalog::Character& character,
	const PaletteCatalog::Palette& palette)
{
	const bool hasDoppel = BasePals::Has(character.chara, BasePals::kSummonSet);

	if (!hasDoppel)
		m_showDoppel = false;

	if (hasDoppel)
	{
		if (ImGui::RadioButton(TrLabel("Character"), !m_showDoppel))
			m_showDoppel = false;

		ImGui::SameLine();

		if (ImGui::RadioButton(TrLabel("Doppel"), m_showDoppel))
			m_showDoppel = true;
	}

	ComposePreviewPalette(character.chara, palette, m_showDoppel, m_previewPalette);

	const int sheetSet = m_showDoppel ? BasePals::kSummonSet : BasePals::kCharacterSet;
	const bool hasBasePal = BasePals::Has(character.chara, sheetSet);
	const float avail = ImGui::GetContentRegionAvail().x;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const bool sideBySide = hasBasePal && avail >= Ui::Scaled(kSideBySideThreshold);
	const float renderWidth = sideBySide ? (avail - spacing) * 0.5f : avail;
	const float maxRenderHeight = Ui::Scaled(kRenderMaxHeight);

	ImGui::BeginGroup();
	ImGui::TextDisabled("%s", Tr("Character render"));

	if (!m_preview.Draw(character.chara, m_previewFrame, m_previewPalette, renderWidth, maxRenderHeight))
		ImGui::TextDisabled("%s", Tr("Character sprite unavailable."));

	DrawPosePicker(character.chara);
	ImGui::EndGroup();

	if (!hasBasePal)
		return;

	if (sideBySide)
		ImGui::SameLine();
	else
		ImGui::Spacing();

	ImGui::BeginGroup();
	ImGui::TextDisabled("%s", Tr("BasePal"));

	if (!m_thumbnails.DrawSheet(character.chara, m_previewPalette, renderWidth, sheetSet))
		ImGui::TextDisabled("%s", Tr("Reading the picture..."));

	ImGui::EndGroup();
}

void PaletteLibraryWindow::DrawDetails()
{
	if (m_selected == nullptr || m_selectedCharacter == nullptr)
	{
		ImGui::TextWrapped("%s", Tr("Pick a palette to see it here."));
		return;
	}

	const PaletteCatalog::Character& character = *m_selectedCharacter;
	const PaletteCatalog::Palette& palette = *m_selected;

	if (m_picks.Count() > 1 && m_picksChara == character.chara)
	{
		DrawPickedDetails(character);
		return;
	}

	ImGui::TextDisabled("%s", character.name.c_str());
	ImGui::TextWrapped("%s", palette.title.c_str());

	if (palette.info.creator[0] != '\0')
		ImGui::TextDisabled(Tr("by %s"), palette.info.creator);

	if (palette.info.description[0] != '\0')
		ImGui::TextWrapped("%s", palette.info.description);

	ImGui::Spacing();
	DrawPreviews(character, palette);
	ImGui::Spacing();

	ImGui::TextUnformatted(Tr("Colour slot"));
	ColourSlotCombo::Draw(character.chara, palette.file.c_str());

	ImGui::Spacing();

	DrawWearButtons(character, palette);

	ImGui::Spacing();
	m_online.DrawPublishButton(character.chara, { { palette.file, palette.title, palette.info.creator } });
}

void PaletteLibraryWindow::DrawWearButtons(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette)
{
	if (!GameState::AllowsPalettes())
	{
		ImGui::TextDisabled("%s", Tr("During a match, you can wear it from here."));
		return;
	}

	bool any = false;

	for (int player = 0; player < kPlayers; ++player)
	{
		if (m_wornChara[player] != character.chara)
			continue;

		any = true;

		ImGui::PushID(player);
		ImGui::BeginDisabled(!PaletteControl::CanEdit(player));

		char label[48] = {};
		sprintf_s(label, Tr("Wear on P%d"), player + 1);

		if (ImGui::Button(label))
			PaletteChoice::Wear(player, palette.file.c_str());

		ImGui::SameLine();

		sprintf_s(label, Tr("Edit on P%d"), player + 1);

		if (ImGui::Button(label) && PaletteChoice::Wear(player, palette.file.c_str()))
			OpenPaletteEditor();

		ImGui::EndDisabled();
		ImGui::PopID();
	}

	if (!any)
		ImGui::TextDisabled("%s", Tr("This character is not in the match."));
}
