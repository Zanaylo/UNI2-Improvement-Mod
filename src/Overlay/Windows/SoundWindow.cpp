#include "Overlay/Windows/SoundWindow.h"

#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Game/Audio/AnnouncerImport.h"
#include "Game/Audio/AnnouncerRoster.h"
#include "Game/Audio/CharaSounds.h"
#include "Game/Audio/SoundOwners.h"
#include "Game/Audio/SoundPacks.h"
#include "Game/Audio/SoundsReadme.h"
#include "Game/Audio/VoiceBatch.h"
#include "Game/Audio/VoiceImport.h"
#include "Overlay/Widgets/BoldText.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <Windows.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>

namespace {

constexpr float kScreenShare = 0.85f;
constexpr float kWidest = 1600.0f;
constexpr float kTallest = 950.0f;
constexpr float kSmallestWidth = 760.0f;
constexpr float kSmallestHeight = 480.0f;
constexpr float kSidebarWidth = 270.0f;
constexpr float kRowThumbWidth = 56.0f;
constexpr float kRowThumbHeight = 42.0f;
constexpr float kHeaderThumbWidth = 68.0f;
constexpr float kHeaderThumbHeight = 50.0f;
constexpr float kRounding = 4.0f;
constexpr float kMinTableHeight = 200.0f;
constexpr int kAnnouncerColumns = 4;

constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);

constexpr const char* kGame = "UNI2";
constexpr const char* kZipFilter = "Sound pack (*.zip)\0*.zip\0All files\0*.*\0";
constexpr const char* kAudioFilter =
	"Sound (*.ogg;*.wav;*.mp3)\0*.ogg;*.wav;*.mp3\0All files\0*.*\0";
constexpr const char* kSavedSoundFilter = "Sound (*.ogg;*.wav)\0*.ogg;*.wav\0All files\0*.*\0";
constexpr const char* kNewPackPopup = "Make a pack";
constexpr const char* kRemovePackPopup = "Remove the pack";
constexpr const char* kBatchPopup = "Replace several sounds";
constexpr float kBatchTableHeight = 300.0f;

const SoundPacks::Pack* PackById(const char* id)
{
	for (int i = 0; i < SoundPacks::Count(); ++i)
	{
		const SoundPacks::Pack* const pack = SoundPacks::Get(i);

		if (pack != nullptr && pack->id == id)
			return pack;
	}

	return nullptr;
}

const char* LabelFor(const char* id)
{
	if (id == nullptr || id[0] == '\0')
		return kGame;

	const SoundPacks::Pack* const pack = PackById(id);

	return pack != nullptr ? pack->name.c_str() : id;
}

bool Holds(const std::string& text, const char* needle)
{
	if (needle[0] == '\0')
		return true;

	const size_t length = strlen(needle);

	if (text.size() < length)
		return false;

	for (size_t at = 0; at + length <= text.size(); ++at)
	{
		if (_strnicmp(text.c_str() + at, needle, length) == 0)
			return true;
	}

	return false;
}

std::string NameOf(const std::string& path)
{
	const size_t slash = path.find_last_of("\\/");

	return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool WheelPicked(int& value, int count)
{
	if (count <= 0 || !ImGui::IsItemHovered())
		return false;

	const float wheel = ImGui::GetIO().MouseWheel;

	if (wheel == 0.0f)
		return false;

	ImGui::GetIO().MouseWheel = 0.0f;

	const int next = value + (wheel > 0.0f ? -1 : 1);

	if (next < 0 || next >= count || next == value)
		return false;

	value = next;
	return true;
}

bool DrawCategoryPill(const char* label, bool active)
{
	if (active)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ModStyle::kAccent);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ModStyle::kAccentBright);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModStyle::kAccent);
		ImGui::PushStyleColor(ImGuiCol_Text, ModStyle::kAccentText);
	}
	else
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ModStyle::kCard);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ModStyle::kCardEdge);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModStyle::kCardEdge);
		ImGui::PushStyleColor(ImGuiCol_Text, ModStyle::kText);
	}

	const bool clicked = ImGui::Button(label);
	ImGui::PopStyleColor(4);
	return clicked;
}

}

SoundWindow::SoundWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void SoundWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = (std::min)(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(kSmallestWidth, kSmallestHeight),
		ImVec2(FLT_MAX, FLT_MAX));
}

void SoundWindow::OnClosed()
{
	m_portraits.Release();
	m_art.Release();
}

void SoundWindow::Draw()
{
	m_portraits.BeginFrame();
	m_art.BeginFrame();
	PumpDialogs();

	if (m_mbtlImporting && !AnnouncerImport::IsBusy())
	{
		m_mbtlImporting = false;
		m_portraits.Release();
	}

	if (CharaSounds::LoadedChara() < 0 && !CharaSounds::IsLoading())
		Reload();

	if (m_status[0] != '\0')
		UiText::Muted("%s", m_status);

	if (!ImGui::BeginTabBar("sound"))
		return;

	if (ImGui::BeginTabItem(TrLabel("Voices and sound")))
	{
		DrawReplace();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("MBTL announcers")))
	{
		DrawAnnouncers();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Packs")))
	{
		DrawPacks();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Help")))
	{
		DrawHowTo();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
}

void SoundWindow::Reload()
{
	CharaSounds::Load(m_chara);
}

void SoundWindow::SelectOwner(int owner)
{
	if (owner == m_chara && CharaSounds::LoadedChara() == owner)
		return;

	m_chara = owner;
	m_selectedRow = -1;
	m_groupFilter.clear();

	if (!SoundOwners::IsFighter(owner))
		m_category = Category::Voices;

	Reload();
}

void SoundWindow::DrawOwnerThumb(int owner, const ImVec2& box)
{
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + box.x, corner.y + box.y);

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, Ui::Scaled(kRounding));

	if (m_portraits.Draw(draw, owner, corner, box, false))
	{
		draw->AddRect(corner, bottomRight, ImGui::GetColorU32(ModStyle::kCardEdge),
			Ui::Scaled(kRounding));
		ImGui::Dummy(box);
		return;
	}

	m_art.DrawPlaceholder(SoundOwners::Name(owner), box);
}

void SoundWindow::DrawOwnerMenu(int owner)
{
	const char* const current = SoundPacks::ChoiceFor(owner);

	if (ImGui::MenuItem(kGame, nullptr, current[0] == '\0'))
	{
		SoundPacks::Choose(owner, std::string());

		if (owner == m_chara)
			CharaSounds::Restate();
	}

	for (int i = 0; i < SoundPacks::Count(); ++i)
	{
		const SoundPacks::Pack* const pack = SoundPacks::Get(i);

		if (pack == nullptr || !SoundPacks::Covers(*pack, owner))
			continue;

		const bool active = pack->id == current;

		if (ImGui::MenuItem(pack->name.c_str(), nullptr, active))
		{
			SoundPacks::Choose(owner, pack->id);

			if (owner == m_chara)
				CharaSounds::Restate();
		}
	}

	if (SoundOwners::IsFighter(owner))
	{
		ImGui::Separator();

		if (ImGui::MenuItem(TrLabel("Get this voice from UNI or a mod..."), nullptr, false,
			!VoiceImport::IsBusy() && !m_uni.IsRunning()))
		{
			SelectOwner(owner);
			PickUniFolder();
		}
	}

	const std::string folder = SoundPacks::FolderOf(current);

	if (!folder.empty())
	{
		ImGui::Separator();

		if (ImGui::MenuItem(TrLabel("Open pack folder")))
			ShellOpen::Open(folder);
	}
}

void SoundWindow::DrawOwnerRow(int owner)
{
	const char* const name = SoundOwners::Name(owner);

	if (!Holds(name, m_ownerFilter))
		return;

	const bool selected = owner == m_chara;
	const ImVec2 thumb = Ui::Scaled(kRowThumbWidth, kRowThumbHeight);
	const char* const choice = SoundPacks::ChoiceFor(owner);
	const char* const detail = LabelFor(choice);
	const float wrap = (std::max)(Ui::Scaled(90.0f),
		ImGui::GetContentRegionAvail().x - thumb.x - Ui::Scaled(18.0f));

	ImGui::PushID(owner);

	if (ListRow::Begin(selected, thumb.y))
		SelectOwner(owner);

	DrawOwnerThumb(owner, thumb);
	ImGui::SameLine();
	ListRow::Texts(name, detail, wrap);

	if (ImGui::BeginPopup(ListRow::kMenu))
	{
		DrawOwnerMenu(owner);
		ImGui::EndPopup();
	}

	ImGui::PopID();
}

void SoundWindow::DrawOwnerSidebar(float width, float height)
{
	if (!ImGui::BeginChild("##soundowners", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##ownersearch", Tr("Search character"),
		m_ownerFilter, sizeof(m_ownerFilter));

	const int count = SoundOwners::Count();

	ImGui::SeparatorText(Tr("Voices"));

	for (int i = 0; i < count; ++i)
	{
		const int owner = SoundOwners::At(i);

		if (SoundOwners::IsFighter(owner))
			DrawOwnerRow(owner);
	}

	ImGui::SeparatorText(Tr("Announcers"));

	for (int i = 0; i < count; ++i)
	{
		const int owner = SoundOwners::At(i);

		if (!SoundOwners::IsFighter(owner) && SoundOwners::IsInstalled(owner))
			DrawOwnerRow(owner);
	}

	ImGui::EndChild();
}

void SoundWindow::DrawOwnerHeader()
{
	const ImVec2 thumb = Ui::Scaled(kHeaderThumbWidth, kHeaderThumbHeight);
	const char* const choice = SoundPacks::ChoiceFor(m_chara);
	const std::string packFolder = SoundPacks::FolderOf(choice);

	DrawOwnerThumb(m_chara, thumb);
	ImGui::SameLine(0.0f, Ui::Scaled(10.0f));
	ImGui::BeginGroup();

	const char* const ownerName = SoundOwners::Name(m_chara);
	BoldText::Draw(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
		ImGui::GetColorU32(ModStyle::kText), ownerName);
	ImGui::Dummy(BoldText::Size(ownerName));

	ImGui::SetNextItemWidth(Ui::Scaled(220.0f));
	DrawChooser("##pack", m_chara);

	ImGui::SameLine();
	ImGui::BeginDisabled(CharaSounds::IsLoading());

	if (ImGui::Button(TrLabel("Reload")))
		Reload();

	ImGui::EndDisabled();

	if (!packFolder.empty())
	{
		ImGui::SameLine();

		if (ImGui::Button(TrLabel("Open pack folder")))
			ShellOpen::Open(packFolder);
	}

	if (SoundOwners::IsFighter(m_chara))
	{
		ImGui::SameLine();
		DrawGetVoice();
	}

	ImGui::EndGroup();
}

void SoundWindow::DrawCategoryBar()
{
	if (!SoundOwners::IsFighter(m_chara))
		return;

	char voicesLabel[64] = {};
	char sfxLabel[64] = {};
	char allLabel[64] = {};

	sprintf_s(voicesLabel, "%s (%d)###catVoices", Tr("Voices"), m_voiceCount);
	sprintf_s(sfxLabel, "%s (%d)###catSfx", Tr("Sound effects"), m_sfxCount);
	sprintf_s(allLabel, "%s (%d)###catAll", Tr("All"), m_voiceCount + m_sfxCount);

	if (DrawCategoryPill(voicesLabel, m_category == Category::Voices))
	{
		m_category = Category::Voices;
		m_groupFilter.clear();
	}

	ImGui::SameLine();

	if (DrawCategoryPill(sfxLabel, m_category == Category::SoundEffects))
	{
		m_category = Category::SoundEffects;
		m_groupFilter.clear();
	}

	ImGui::SameLine();

	if (DrawCategoryPill(allLabel, m_category == Category::All))
	{
		m_category = Category::All;
		m_groupFilter.clear();
	}

	ImGui::SameLine();
	UiText::Help("Voices lists only this character's own voice lines. Sound effects lists the "
		"shared battle and hit effects this character uses. Existing voice packs keep working the "
		"same way.");
}

void SoundWindow::DrawFilterStrip()
{
	ImGui::SetNextItemWidth(Ui::Scaled(190.0f));
	ImGui::InputTextWithHint("##filter", Tr("Search by name or line"), m_filter, sizeof(m_filter));

	if (m_groups.size() > 1)
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth(Ui::Scaled(150.0f));

		const char* const preview = m_groupFilter.empty() ? Tr("All groups") : m_groupFilter.c_str();

		if (ImGui::BeginCombo("##groupfilter", preview))
		{
			if (ImGui::Selectable(Tr("All groups"), m_groupFilter.empty()))
				m_groupFilter.clear();

			for (const std::string& group : m_groups)
			{
				if (ImGui::Selectable(group.c_str(), m_groupFilter == group))
					m_groupFilter = group;
			}

			ImGui::EndCombo();
		}
	}

	ImGui::SameLine();
	ImGui::Checkbox(TrLabel("Only replaced"), &m_onlyReplaced);

	ImGui::SameLine();

	const int categoryTotal = m_category == Category::Voices ? m_voiceCount
		: (m_category == Category::SoundEffects ? m_sfxCount : m_voiceCount + m_sfxCount);
	const int shown = static_cast<int>(m_visible.size());

	if (shown == categoryTotal)
		UiText::Muted("%d sounds", categoryTotal);
	else
		UiText::Muted("%d of %d sounds", shown, categoryTotal);

	DrawBatchButton();
}

bool SoundWindow::MatchesCategory(bool shared) const
{
	if (!SoundOwners::IsFighter(m_chara))
		return true;

	switch (m_category)
	{
	case Category::Voices:
		return !shared;
	case Category::SoundEffects:
		return shared;
	default:
		return true;
	}
}

bool SoundWindow::Wanted(int index) const
{
	const CharaSounds::Entry* const entry = CharaSounds::Get(index);

	if (entry == nullptr || !MatchesCategory(entry->shared))
		return false;

	if (!m_groupFilter.empty() && entry->group != m_groupFilter)
		return false;

	if (m_onlyReplaced && entry->state != CharaSounds::State_Pack)
		return false;

	return Holds(entry->file, m_filter) || Holds(entry->note, m_filter) ||
		Holds(entry->group, m_filter);
}

void SoundWindow::AskForPack(int index)
{
	m_wanted = index;

	if (SoundPacks::ChoiceFor(m_chara)[0] != '\0')
	{
		m_replacing = index;
		m_replace.BeginOpen("Choose a sound to use instead", kAudioFilter);
		return;
	}

	sprintf_s(m_packName, "My %s", SoundOwners::Name(m_chara));
	m_askPack = true;
}

bool SoundWindow::IsSelected(int index) const
{
	return index >= 0 && index < static_cast<int>(m_selected.size()) && m_selected[index] != 0;
}

void SoundWindow::SetSelected(int index, bool selected)
{
	if (index < 0)
		return;

	if (index >= static_cast<int>(m_selected.size()))
		m_selected.resize(static_cast<size_t>(index) + 1, 0);

	if (IsSelected(index) == selected)
		return;

	m_selected[index] = selected ? 1 : 0;
	m_selectionCount += selected ? 1 : -1;
}

void SoundWindow::ClearSelection()
{
	std::fill(m_selected.begin(), m_selected.end(), static_cast<char>(0));
	m_selectionCount = 0;
}

void SoundWindow::SelectOnly(int index)
{
	ClearSelection();
	SetSelected(index, true);
	m_selectedRow = index;
}

void SoundWindow::SelectRange(int anchor, int index)
{
	const auto from = std::find(m_visible.begin(), m_visible.end(), anchor);
	const auto to = std::find(m_visible.begin(), m_visible.end(), index);

	if (from == m_visible.end() || to == m_visible.end())
	{
		SelectOnly(index);
		return;
	}

	ClearSelection();

	const auto first = (std::min)(from, to);
	const auto last = (std::max)(from, to);

	for (auto row = first; row <= last; ++row)
		SetSelected(*row, true);
}

void SoundWindow::ClickRow(int index)
{
	const ImGuiIO& io = ImGui::GetIO();

	if (io.KeyShift && m_selectedRow >= 0)
	{
		SelectRange(m_selectedRow, index);
		return;
	}

	if (io.KeyCtrl)
	{
		SetSelected(index, !IsSelected(index));
		m_selectedRow = index;
		return;
	}

	SelectOnly(index);
}

std::vector<int> SoundWindow::SelectedIndices() const
{
	std::vector<int> indices;
	indices.reserve(static_cast<size_t>(m_selectionCount));

	for (size_t index = 0; index < m_selected.size(); ++index)
	{
		if (m_selected[index] != 0)
			indices.push_back(static_cast<int>(index));
	}

	return indices;
}

void SoundWindow::OpenBatchDialog()
{
	m_replaceMany.BeginOpenMany("Choose the new sounds (you can pick several)", kAudioFilter);
}

void SoundWindow::AskForBatch()
{
	if (m_replaceMany.IsRunning() || m_selectionCount == 0)
		return;

	if (SoundPacks::ChoiceFor(m_chara)[0] != '\0')
	{
		OpenBatchDialog();
		return;
	}

	m_wanted = -1;
	m_batchWanted = true;
	sprintf_s(m_packName, "My %s", SoundOwners::Name(m_chara));
	m_askPack = true;
}

void SoundWindow::PlanBatch(const std::vector<std::string>& files)
{
	const std::vector<int> lines = SelectedIndices();
	std::vector<std::string> stems;
	stems.reserve(lines.size());

	for (const int index : lines)
	{
		const CharaSounds::Entry* const entry = CharaSounds::Get(index);
		stems.push_back(entry != nullptr ? entry->stem : std::string());
	}

	const VoiceBatch::Plan plan = VoiceBatch::Match(stems, files);

	m_batch.clear();

	for (const VoiceBatch::Pair& pair : plan.pairs)
		m_batch.push_back({ lines[static_cast<size_t>(pair.line)], pair.file });

	m_batchUnusedFiles = plan.unusedFiles;
	m_batchUntouched = plan.untouchedLines;
	m_askBatch = !m_batch.empty();
}

void SoundWindow::DrawBatchButton()
{
	if (m_selectionCount < 2)
		return;

	ImGui::SameLine();

	const std::string label = TrFormat("Replace the %d selected...", m_selectionCount);

	if (ImGui::SmallButton(label.c_str()))
		AskForBatch();
}

void SoundWindow::DrawBatchConfirm()
{
	if (m_askBatch)
	{
		ImGui::OpenPopup(kBatchPopup);
		m_askBatch = false;
	}

	if (!ImGui::BeginPopupModal(kBatchPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	UiText::Muted("A file named like a sound goes to that sound. The other files follow name order.");

	const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
	const float height = (std::min)(Ui::Scaled(kBatchTableHeight),
		ImGui::GetTextLineHeightWithSpacing() * (static_cast<float>(m_batch.size()) + 1.5f));

	if (ImGui::BeginTable("##batch", 2, flags, ImVec2(Ui::Scaled(460.0f), height)))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(Tr("Sound"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(150.0f));
		ImGui::TableSetupColumn(Tr("New file"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableHeadersRow();

		for (const CharaSounds::Swap& swap : m_batch)
		{
			const CharaSounds::Entry* const entry = CharaSounds::Get(swap.index);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(entry != nullptr ? entry->stem.c_str() : "?");
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(NameOf(swap.source).c_str());
		}

		ImGui::EndTable();
	}

	if (m_batchUnusedFiles > 0)
		UiText::Warn("%d file(s) left over: there are more files than selected sounds.", m_batchUnusedFiles);

	if (m_batchUntouched > 0)
		UiText::Warn("%d selected sound(s) keep what they play: there are fewer files than sounds.", m_batchUntouched);

	ImGui::Spacing();

	const std::string confirm = TrFormat("Replace %d", static_cast<int>(m_batch.size()));

	if (ImGui::Button(confirm.c_str(), Ui::Scaled(140.0f, 0.0f)))
	{
		CharaSounds::ReplaceMany(m_batch, m_status, sizeof(m_status));
		m_batch.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel"), Ui::Scaled(110.0f, 0.0f)))
	{
		m_batch.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void SoundWindow::DrawRow(int index)
{
	const CharaSounds::Entry* const entry = CharaSounds::Get(index);

	if (entry == nullptr)
		return;

	const CharaSounds::State state = entry->state;
	const bool isSelected = IsSelected(index);

	ImGui::PushID(index);
	ImGui::TableNextRow();

	ImGui::TableNextColumn();

	const ImGuiSelectableFlags rowFlags = ImGuiSelectableFlags_SpanAllColumns |
		ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick;

	if (ImGui::Selectable(entry->group.c_str(), isSelected, rowFlags))
	{
		ClickRow(index);

		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			CharaSounds::Play(index, m_status, sizeof(m_status));
	}

	if (ImGui::BeginPopupContextItem("##soundrow"))
	{
		if (!isSelected)
			SelectOnly(index);

		if (ImGui::MenuItem(TrLabel("Play")))
			CharaSounds::Play(index, m_status, sizeof(m_status));

		if (m_selectionCount > 1)
		{
			const std::string label = TrFormat("Replace the %d selected...", m_selectionCount);

			if (ImGui::MenuItem(label.c_str(), nullptr, false, !m_replaceMany.IsRunning()))
				AskForBatch();
		}

		if (ImGui::MenuItem(TrLabel("New..."), nullptr, false, !m_replace.IsRunning()))
			AskForPack(index);

		if (ImGui::MenuItem(TrLabel("Save..."), nullptr, false, !m_save.IsRunning()))
		{
			m_saving = index;
			m_save.BeginSave("Save this sound", kSavedSoundFilter, entry->file.c_str());
		}

		if (ImGui::MenuItem(TrLabel("Back to original"), nullptr, false,
			state == CharaSounds::State_Pack))
		{
			CharaSounds::UseGame(index, m_status, sizeof(m_status));
		}

		const std::string packFolder = SoundPacks::FolderOf(SoundPacks::ChoiceFor(m_chara));

		if (!packFolder.empty())
		{
			ImGui::Separator();

			if (ImGui::MenuItem(TrLabel("Open pack folder")))
				ShellOpen::Open(packFolder);
		}

		ImGui::EndPopup();
	}

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(entry->stem.c_str());

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(entry->note.c_str());

	ImGui::TableNextColumn();

	if (state == CharaSounds::State_Pack)
		UiText::Good("%s", NameOf(entry->yours).c_str());
	else
		UiText::Muted("UNI2's");

	ImGui::TableNextColumn();

	if (ImGui::SmallButton(TrLabel("Play")))
		CharaSounds::Play(index, m_status, sizeof(m_status));

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("New...")) && !m_replace.IsRunning())
		AskForPack(index);

	if (state == CharaSounds::State_Pack)
	{
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Reset")))
			CharaSounds::UseGame(index, m_status, sizeof(m_status));

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", Tr("Back to original"));
	}

	ImGui::PopID();
}

void SoundWindow::UpdateVisible()
{
	if (m_revision != SoundPacks::Revision())
	{
		m_revision = SoundPacks::Revision();
		CharaSounds::Restate();
	}

	const int count = CharaSounds::Count();
	const int chara = CharaSounds::LoadedChara();

	if (count == m_visibleFor && chara == m_visibleChara &&
		m_category == m_visibleCategory &&
		m_groupFilter == m_visibleGroup &&
		m_onlyReplaced == m_visibleOnlyReplaced &&
		m_revision == m_visibleRevision &&
		strcmp(m_filter, m_visibleFilter) == 0)
	{
		return;
	}

	if (chara != m_visibleChara || count != m_visibleFor)
	{
		ClearSelection();
		m_selected.assign(static_cast<size_t>(count), 0);
		m_selectedRow = -1;
	}

	m_visibleFor = count;
	m_visibleChara = chara;
	m_visibleCategory = m_category;
	m_visibleGroup = m_groupFilter;
	m_visibleOnlyReplaced = m_onlyReplaced;
	m_visibleRevision = m_revision;
	strncpy_s(m_visibleFilter, m_filter, _TRUNCATE);

	m_voiceCount = 0;
	m_sfxCount = 0;
	m_groups.clear();
	m_visible.clear();

	for (int index = 0; index < count; ++index)
	{
		const CharaSounds::Entry* const entry = CharaSounds::Get(index);

		if (entry == nullptr)
			continue;

		if (entry->shared)
			++m_sfxCount;
		else
			++m_voiceCount;

		if (MatchesCategory(entry->shared) &&
			std::find(m_groups.begin(), m_groups.end(), entry->group) == m_groups.end())
		{
			m_groups.push_back(entry->group);
		}

		if (Wanted(index))
			m_visible.push_back(index);
	}
}

void SoundWindow::DrawList(float height)
{
	if (CharaSounds::Count() == 0)
	{
		if (ImGui::BeginChild("##emptysounds", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
			UiText::Muted(CharaSounds::IsLoading() ? "Reading..." : "Nothing loaded yet.");

		ImGui::EndChild();
		return;
	}

	const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
		ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;

	if (!ImGui::BeginTable("sounds", 5, flags, ImVec2(0.0f, height)))
		return;

	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn(Tr("Where"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(120.0f));
	ImGui::TableSetupColumn(Tr("Sound"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(155.0f));
	ImGui::TableSetupColumn(Tr("Line"), ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn(Tr("Playing"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(150.0f));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(165.0f));
	ImGui::TableHeadersRow();

	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_visible.size()));

	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			DrawRow(m_visible[row]);
	}

	ImGui::EndTable();
}

void SoundWindow::DrawNewPack()
{
	if (m_askPack)
	{
		ImGui::OpenPopup(kNewPackPopup);
		m_askPack = false;
	}

	if (!ImGui::BeginPopupModal(kNewPackPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	UiText::Muted("%s still uses UNI2's sounds. Your changes are saved in a pack, so give "
		"it a name. The name is also its folder, which is what you send to a friend.",
		SoundOwners::Name(m_chara));

	ImGui::Spacing();
	ImGui::SetNextItemWidth(Ui::Scaled(280.0f));
	ImGui::InputText("##packname", m_packName, sizeof(m_packName));

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Create"), Ui::Scaled(110.0f, 0.0f)))
	{
		std::string id;

		if (SoundPacks::Create(m_packName, m_chara, id, m_status, sizeof(m_status)))
		{
			SoundPacks::Choose(m_chara, id);
			CharaSounds::Restate();

			if (m_wanted >= 0 && !m_replace.IsRunning())
			{
				m_replacing = m_wanted;
				m_replace.BeginOpen("Choose a sound to use instead", kAudioFilter);
			}

			if (m_batchWanted && !m_replaceMany.IsRunning())
				OpenBatchDialog();

			m_batchWanted = false;

			ImGui::CloseCurrentPopup();
		}
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel"), Ui::Scaled(110.0f, 0.0f)))
	{
		m_wanted = -1;
		m_batchWanted = false;
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void SoundWindow::PickUniFolder()
{
	m_uni.BeginFolder("Pick an UNDER NIGHT IN-BIRTH folder or a voice mod folder");
}

void SoundWindow::TakeUniFolder(const std::string& picked)
{
	const VoiceImport::Source source = VoiceImport::Detect(picked.c_str());

	if (!VoiceImport::IsSupported(source))
	{
		sprintf_s(m_status, "that folder holds %s", VoiceImport::SourceName(source));
		return;
	}

	m_importing = VoiceImport::Begin(picked.c_str(), m_chara);
}

void SoundWindow::DrawGetVoice()
{
	if (m_importing && !VoiceImport::IsBusy())
	{
		m_importing = false;
		Reload();
	}

	ImGui::BeginDisabled(VoiceImport::IsBusy());

	if (ImGui::Button(TrLabel("Get this voice from UNI or a mod...")) && !m_uni.IsRunning())
		PickUniFolder();

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help("Pick a folder with UNIclr.exe, UNIst.exe or UNIEL.exe to take that game's voice "
		"for this character, matched line by line. Or pick a voice mod for this game (a folder "
		"with an se folder inside) to take this character's sounds from it. Either way you get a "
		"pack for this character only, and running it again replaces what it added. Story and win "
		"quotes stay as they are, because UNI2 has new ones.");

	if (VoiceImport::IsBusy())
	{
		ImGui::ProgressBar(VoiceImport::Progress() / 100.0f, Ui::Scaled(220.0f, 0.0f));
		UiText::Warn("%s", VoiceImport::StatusText());
		return;
	}

	if (VoiceImport::Progress() == 0)
		return;

	const SoundPacks::Pack* const pack = PackById(VoiceImport::PackId());

	if (pack == nullptr)
	{
		UiText::Muted("%s", VoiceImport::StatusText());
		return;
	}

	if (pack->converting > 0)
	{
		UiText::Warn("converting %d file(s) to Ogg. The voice works once this is done.",
			pack->converting);
		return;
	}

	UiText::Good("%s is ready. Leave the match and come back to hear it.", pack->name.c_str());
}

void SoundWindow::DrawReplace()
{
	UpdateVisible();
	DrawNewPack();
	DrawBatchConfirm();

	const float footerLines = CharaSounds::StatusText()[0] != '\0' ? 2.2f : 1.2f;
	const float footerHeight = ImGui::GetTextLineHeightWithSpacing() * footerLines +
		ImGui::GetStyle().ItemSpacing.y;
	const float bodyHeight = (std::max)(Ui::Scaled(kMinTableHeight),
		ImGui::GetContentRegionAvail().y - footerHeight);

	DrawOwnerSidebar(Ui::Scaled(kSidebarWidth), bodyHeight);
	ImGui::SameLine();

	if (ImGui::BeginChild("##soundpane", ImVec2(0.0f, bodyHeight), ImGuiChildFlags_None))
	{
		DrawOwnerHeader();
		ImGui::Separator();
		DrawCategoryBar();
		DrawFilterStrip();
		ImGui::Spacing();

		const float tableHeight = (std::max)(Ui::Scaled(120.0f), ImGui::GetContentRegionAvail().y);
		DrawList(tableHeight);
	}

	ImGui::EndChild();

	UiText::Muted("Double-click a sound to play it. Right-click a sound or character for more options.");
	UiText::Muted("Ctrl+click or Shift+click picks several sounds, then Replace the selected gives them new files in one go.");

	if (CharaSounds::StatusText()[0] != '\0')
		UiText::Muted("%s", CharaSounds::StatusText());
}

void SoundWindow::DrawChooser(const char* label, int owner)
{
	const char* const current = SoundPacks::ChoiceFor(owner);
	const bool missing = current[0] != '\0' && PackById(current) == nullptr;

	std::vector<const SoundPacks::Pack*> offered;

	for (int i = 0; i < SoundPacks::Count(); ++i)
	{
		const SoundPacks::Pack* const pack = SoundPacks::Get(i);

		if (pack != nullptr && SoundPacks::Covers(*pack, owner))
			offered.push_back(pack);
	}

	int at = 0;

	for (size_t i = 0; i < offered.size(); ++i)
	{
		if (offered[i]->id == current)
			at = static_cast<int>(i) + 1;
	}

	if (missing)
		at = -1;

	int picked = at;

	if (ImGui::BeginCombo(label, missing ? kGame : LabelFor(current)))
	{
		if (ImGui::Selectable(kGame, at == 0))
			picked = 0;

		for (size_t i = 0; i < offered.size(); ++i)
		{
			if (ImGui::Selectable(offered[i]->name.c_str(), at == static_cast<int>(i) + 1))
				picked = static_cast<int>(i) + 1;
		}

		ImGui::EndCombo();
	}

	WheelPicked(picked, static_cast<int>(offered.size()) + 1);

	if (picked == at)
		return;

	SoundPacks::Choose(owner, picked == 0 ? std::string() : offered[picked - 1]->id);

	if (owner == m_chara)
		CharaSounds::Restate();
}

void SoundWindow::DrawRemovePack()
{
	if (!ImGui::BeginPopupModal(kRemovePackPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::TextUnformatted(Tr("Delete this pack and everything in it?"));
	UiText::Muted("%s", m_removing.c_str());
	ImGui::Spacing();
	UiText::Muted("UNI2's sounds are not touched. Characters using it go back to them.");
	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Delete"), Ui::Scaled(110.0f, 0.0f)))
	{
		SoundPacks::Remove(m_removing, m_status, sizeof(m_status));
		m_removing.clear();
		Reload();
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel"), Ui::Scaled(110.0f, 0.0f)))
	{
		m_removing.clear();
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void SoundWindow::DrawPacks()
{
	UiText::Muted("%s", SoundPacks::StatusText());
	UiText::Muted("%s", SoundPacks::Root().c_str());

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Rescan")))
		SoundPacks::RequestScan();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Import a zip...")) && !m_import.IsRunning())
		m_import.BeginOpen("Choose a sound pack", kZipFilter);

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Open the folder")))
		ShellOpen::Open(SoundPacks::Root());

	ImGui::Spacing();

	const float height = (std::max)(Ui::Scaled(kMinTableHeight), ImGui::GetContentRegionAvail().y);

	if (!ImGui::BeginTable("packs", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
		ImVec2(0.0f, height)))
	{
		return;
	}

	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn(Tr("Pack"));
	ImGui::TableSetupColumn(Tr("From"));
	ImGui::TableSetupColumn(Tr("Contains"));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(180.0f));
	ImGui::TableHeadersRow();

	for (int i = 0; i < SoundPacks::Count(); ++i)
	{
		const SoundPacks::Pack* const pack = SoundPacks::Get(i);

		if (pack == nullptr)
			continue;

		ImGui::PushID(i);
		ImGui::TableNextRow();

		ImGui::TableNextColumn();
		ImGui::TextUnformatted(pack->name.c_str());

		if (!pack->author.empty())
			UiText::Muted("by %s", pack->author.c_str());

		ImGui::TableNextColumn();
		ImGui::TextUnformatted(pack->source.empty() ? "-" : pack->source.c_str());

		ImGui::TableNextColumn();
		ImGui::Text(Tr("%d file(s), %d character(s)"), pack->files,
			static_cast<int>(pack->characters.size()));

		if (pack->shared)
		{
			bool everyone = _stricmp(SoundPacks::SharedChoice(), pack->id.c_str()) == 0;

			if (ImGui::Checkbox(TrLabel("everyone hears its shared sounds"), &everyone))
				SoundPacks::ChooseShared(everyone ? pack->id : std::string());
		}

		if (pack->converting > 0)
			UiText::Muted("converting %d to Ogg...", pack->converting);

		if (pack->rejected > 0)
			UiText::Warn("%d file(s) are not in a readable audio format", pack->rejected);

		ImGui::TableNextColumn();

		if (ImGui::Button(TrLabel("Export...")) && !m_export.IsRunning())
		{
			m_exporting = pack->id;
			m_export.BeginSave("Save the pack", kZipFilter, (pack->id + ".zip").c_str());
		}

		ImGui::SameLine();

		if (ImGui::Button(TrLabel("Remove")))
		{
			m_removing = pack->id;
			ImGui::OpenPopup(kRemovePackPopup);
		}

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", Tr("Deletes this pack from the mod. UNI2's sounds are untouched."));

		DrawRemovePack();

		ImGui::PopID();
	}

	ImGui::EndTable();
}

void SoundWindow::DrawAnnouncers()
{
	UiText::Muted("Takes the announcers from MELTY BLOOD TYPE LUMINA and puts the ticked ones in Customize, "
		"Announcer Character, each with an icon.");

	ImGui::Spacing();
	ImGui::BeginDisabled(AnnouncerImport::IsBusy());

	if (ImGui::Button(TrLabel("Get the MBTL announcers")) && !m_announcers.IsRunning())
	{
		const std::string found = AnnouncerImport::FindGame();

		if (found.empty())
			m_announcers.BeginFolder("Pick the MELTY BLOOD TYPE LUMINA folder");
		else if (AnnouncerImport::Begin(found.c_str()))
			m_mbtlImporting = true;
	}

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help("The menu has room for a limited number. Change the ticks and press the button again to "
		"swap them. The game has to be restarted before they show up.");

	DrawAnnouncerPicks();

	if (AnnouncerImport::IsBusy())
	{
		ImGui::ProgressBar(AnnouncerImport::Progress() / 100.0f, Ui::Scaled(260.0f, 0.0f));
		UiText::Warn("%s", AnnouncerImport::StatusText().c_str());
		return;
	}

	if (AnnouncerImport::Progress() > 0)
		UiText::Muted("%s", AnnouncerImport::StatusText().c_str());
}

void SoundWindow::DrawAnnouncerPicks()
{
	const int capacity = AnnouncerRoster::Capacity();
	const int chosen = AnnouncerRoster::ChosenCount();

	ImGui::Spacing();
	UiText::Muted("Shown in the menu: %d of %d", chosen, capacity);

	if (!ImGui::BeginTable("##announcers", kAnnouncerColumns, ImGuiTableFlags_SizingStretchSame))
		return;

	for (int i = 0; i < AnnouncerRoster::Count(); ++i)
	{
		const AnnouncerRoster::Speaker& speaker = AnnouncerRoster::At(i);
		bool ticked = AnnouncerRoster::IsChosen(speaker.folder);

		ImGui::TableNextColumn();
		ImGui::BeginDisabled(!ticked && chosen >= capacity);

		if (ImGui::Checkbox(speaker.name, &ticked))
			AnnouncerRoster::SetChosen(speaker.folder, ticked);

		ImGui::EndDisabled();
	}

	ImGui::EndTable();
}

void SoundWindow::DrawHowTo()
{
	UiText::Muted("Pick a character on the left, stay on Voices for voice lines or switch to "
		"Sound effects for shared effects, then press New on any line to replace it. Your first "
		"change asks you to name a pack, and later changes go into the same pack.");

	ImGui::Spacing();
	UiText::Muted("The readme explains the folder layout of a hand-made pack, what pack.ini holds, "
		"which formats play and how to share a pack:");

	ImGui::Spacing();
	ImGui::TextUnformatted(SoundsReadme::Path().c_str());

	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Open the readme")))
		ShellOpen::Open(SoundsReadme::Path());

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Open the Sounds folder")))
		ShellOpen::Open(SoundPacks::Root());

	ImGui::Spacing();
	UiText::Muted("A replaced sound loads the next time the character loads its sounds, so you "
		"hear it when you next enter a match or a menu.");
}

void SoundWindow::PumpDialogs()
{
	std::string picked;

	if (m_import.TakeResult(picked) && !picked.empty())
		SoundPacks::Import(picked, m_status, sizeof(m_status));

	if (m_export.TakeResult(picked) && !picked.empty() && !m_exporting.empty())
	{
		SoundPacks::Export(m_exporting, picked, m_status, sizeof(m_status));
		m_exporting.clear();
	}

	if (m_save.TakeResult(picked) && m_saving >= 0)
	{
		if (!picked.empty())
			CharaSounds::Save(m_saving, picked, m_status, sizeof(m_status));

		m_saving = -1;
	}

	std::vector<std::string> pickedMany;

	if (m_replaceMany.TakeResults(pickedMany) && !pickedMany.empty())
		PlanBatch(pickedMany);

	if (m_replace.TakeResult(picked) && m_replacing >= 0)
	{
		if (!picked.empty())
			CharaSounds::Replace(m_replacing, picked, m_status, sizeof(m_status));

		m_replacing = -1;
		m_wanted = -1;
	}

	if (m_uni.TakeResult(picked) && !picked.empty())
		TakeUniFolder(picked);

	if (m_announcers.TakeResult(picked) && !picked.empty())
	{
		if (AnnouncerImport::Begin(picked.c_str()))
			m_mbtlImporting = true;
	}
}
