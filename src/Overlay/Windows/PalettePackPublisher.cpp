#include "Overlay/Windows/PalettePackPublisher.h"

#include "Core/FileSystem.h"
#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Game/Audio/MusicAlbums.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/PaletteCardFace.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Windows/PaletteHubMessages.h"
#include "Palette/PaletteFile.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteLocalPacks.h"
#include "Palette/PaletteManager.h"
#include "Palette/PaletteSearch.h"

#include <imgui_internal.h>

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace {

constexpr const char* kPopup = "###publishpack";
constexpr float kFormWidth = 860.0f;
constexpr float kBodyHeight = 360.0f;
constexpr float kSidebarWidth = 250.0f;
constexpr float kSavedPackWidth = 240.0f;
constexpr float kNameShare = 0.36f;
constexpr float kThumbWidth = 48.0f;
constexpr float kThumbHeight = 36.0f;
constexpr float kRowPadding = 4.0f;
constexpr float kRowTextGap = 2.0f;
constexpr float kRounding = 4.0f;
constexpr float kCheckRadius = 10.0f;
constexpr float kCheckMargin = 5.0f;
constexpr float kSelectedBorder = 2.0f;
constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);
constexpr ImU32 kIncludedOutline = IM_COL32(0x34, 0xd3, 0x99, 255);
constexpr ImU32 kCheckFill = IM_COL32(0x18, 0x9b, 0x6c, 235);
constexpr ImU32 kCheckStroke = IM_COL32(0xff, 0xff, 0xff, 255);
constexpr ImU32 kDimOverlay = IM_COL32(0x0c, 0x0c, 0x10, 110);
const ImVec4 kPlaceholderFill(0.18f, 0.18f, 0.22f, 1.0f);
const ImVec4 kIncludedAccent(0.43f, 0.91f, 0.72f, 1.0f);

std::vector<uint8_t> ReadIfPresent(const std::string& path)
{
	std::vector<uint8_t> bytes;

	if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
		ReadWholeFile(path, bytes);

	return bytes;
}

bool MatchesFilter(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette, const char* filter)
{
	if (filter[0] == '\0')
		return true;

	return PaletteSearch::Matches(character.name.c_str(), filter) ||
		PaletteSearch::Matches(palette.title.c_str(), filter);
}

void DrawCheckBadge(ImDrawList* draw, const ImVec2& corner, float width)
{
	const float radius = Ui::Scaled(kCheckRadius);
	const float margin = Ui::Scaled(kCheckMargin);
	const ImVec2 center(corner.x + width - radius - margin, corner.y + radius + margin);

	draw->AddCircleFilled(center, radius, kCheckFill);
	draw->AddLine(ImVec2(center.x - radius * 0.42f, center.y + radius * 0.02f),
		ImVec2(center.x - radius * 0.10f, center.y + radius * 0.34f), kCheckStroke, Ui::Scaled(2.0f));
	draw->AddLine(ImVec2(center.x - radius * 0.10f, center.y + radius * 0.34f),
		ImVec2(center.x + radius * 0.44f, center.y - radius * 0.30f), kCheckStroke, Ui::Scaled(2.0f));
}

}

PalettePackPublisher::PalettePackPublisher()
	: m_job("palette pack")
{
}

void PalettePackPublisher::Release()
{
	if (m_job.IsBusy())
		return;

	m_job.Abandon();
	m_hasResult = false;
	m_startError.clear();
	m_localSavedNotice.clear();
	m_filter[0] = '\0';
}

bool PalettePackPublisher::IsIncluded(int chara, const std::string& file) const
{
	return m_excluded.count({ chara, file }) == 0;
}

void PalettePackPublisher::SetIncluded(int chara, const std::string& file, bool included)
{
	m_sourcePack = -1;
	m_localSavedNotice.clear();

	if (included)
		m_excluded.erase({ chara, file });
	else
		m_excluded.insert({ chara, file });
}

void PalettePackPublisher::SetVisibleIncluded(const std::vector<PaletteCatalog::Character>& characters, bool included)
{
	m_sourcePack = -1;
	m_localSavedNotice.clear();

	if (m_filter[0] == '\0' && included)
	{
		m_excluded.clear();
		return;
	}

	for (const PaletteCatalog::Character& character : characters)
	{
		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (!MatchesFilter(character, palette, m_filter))
				continue;

			if (included)
				m_excluded.erase({ character.chara, palette.file });
			else
				m_excluded.insert({ character.chara, palette.file });
		}
	}
}

void PalettePackPublisher::ApplySavedPack(int packIndex, const std::vector<PaletteCatalog::Character>& characters)
{
	m_localSavedNotice.clear();
	const PaletteLocalPacks::Pack* const pack = PaletteLocalPacks::At(packIndex);

	if (pack == nullptr)
	{
		m_sourcePack = -1;
		return;
	}

	m_sourcePack = packIndex;
	strncpy_s(m_name, pack->name.c_str(), _TRUNCATE);
	strncpy_s(m_description, pack->description.c_str(), _TRUNCATE);
	m_excluded.clear();

	int firstMatchedChara = -1;

	for (const PaletteCatalog::Character& character : characters)
	{
		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (PaletteLocalPacks::Contains(packIndex, character.chara, palette.file))
			{
				if (firstMatchedChara < 0)
					firstMatchedChara = character.chara;
			}
			else
			{
				m_excluded.insert({ character.chara, palette.file });
			}
		}
	}

	if (firstMatchedChara >= 0)
		m_focusedChara = firstMatchedChara;
}

void PalettePackPublisher::EnsureFocusedCharacter(const std::vector<PaletteCatalog::Character>& characters)
{
	int firstVisible = -1;

	for (const PaletteCatalog::Character& character : characters)
	{
		bool visible = false;

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (MatchesFilter(character, palette, m_filter))
			{
				visible = true;
				break;
			}
		}

		if (!visible)
			continue;

		if (character.chara == m_focusedChara)
			return;

		if (firstVisible < 0)
			firstVisible = character.chara;
	}

	m_focusedChara = firstVisible;
}

void PalettePackPublisher::SaveCurrentAsLocalPack(const std::vector<PaletteCatalog::Character>& characters)
{
	const int packIndex = PaletteLocalPacks::CreateOrGet(m_name, m_description);

	if (packIndex < 0)
		return;

	std::vector<PaletteLocalPacks::Item> items;

	for (const PaletteCatalog::Character& character : characters)
	{
		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (IsIncluded(character.chara, palette.file))
				items.push_back({ character.chara, palette.file });
		}
	}

	PaletteLocalPacks::SetDescription(packIndex, m_description);
	PaletteLocalPacks::ReplaceItems(packIndex, items);
	m_sourcePack = packIndex;
	m_localSavedNotice = TrFormat("Saved local pack \"%s\" with %d palette(s).", m_name, static_cast<int>(items.size()));
}

int PalettePackPublisher::SelectedCount(const std::vector<PaletteCatalog::Character>& characters, int* outCharacters) const
{
	int count = 0;
	int charas = 0;

	for (const PaletteCatalog::Character& character : characters)
	{
		bool any = false;

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (!IsIncluded(character.chara, palette.file))
				continue;

			++count;
			any = true;
		}

		if (any)
			++charas;
	}

	if (outCharacters != nullptr)
		*outCharacters = charas;

	return count;
}

std::vector<PalettePackPublisher::Source> PalettePackPublisher::SelectedSources(
	const std::vector<PaletteCatalog::Character>& characters) const
{
	std::vector<Source> sources;

	for (const PaletteCatalog::Character& character : characters)
	{
		const std::string chara = PaletteManager::GetCharaName(character.chara);

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (!IsIncluded(character.chara, palette.file))
				continue;

			sources.push_back({ chara, palette.title, PaletteLibrary::PathOf(character.chara, palette.file.c_str()),
				PaletteLibrary::PathOf(character.chara, PaletteFile::CompanionOf(palette.file).c_str()), palette.info.creator });
		}
	}

	return sources;
}

std::vector<std::string> PalettePackPublisher::CreatorsOf(const std::vector<Source>& sources)
{
	std::vector<std::string> creators;
	creators.reserve(sources.size());

	for (const Source& source : sources)
		creators.push_back(source.creator);

	return creators;
}

void PalettePackPublisher::StartPublish(const std::vector<PaletteCatalog::Character>& characters)
{
	const std::vector<Source> sources = SelectedSources(characters);
	const std::vector<std::string> credits = m_credit.Resolve(CreatorsOf(sources));
	const std::string name = m_name;
	const std::string description = m_description;

	m_hasResult = false;
	m_startError.clear();
	m_localSavedNotice.clear();

	const Job::Start start = m_job.Run(PaletteHubSignIn::Required, [sources, credits, name, description](
		const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress& progress)
	{
		outcome.total = static_cast<int>(sources.size());
		progress.total = outcome.total;

		PaletteHubProtocol::Pack pack;

		if (!client.CreatePack(token, name, description, pack, outcome.error))
			return;

		for (const auto& [first, end] : PaletteHubProtocol::Batches(sources.size()))
		{
			if (progress.cancel)
			{
				outcome.cancelled = true;
				break;
			}

			std::vector<PaletteHubProtocol::Upload> uploads;

			for (size_t i = first; i < end; ++i)
			{
				PaletteHubProtocol::Upload upload{ sources[i].chara, sources[i].title, {}, ReadIfPresent(sources[i].companionPath),
					credits[i] };

				if (ReadWholeFile(sources[i].path, upload.file))
					uploads.push_back(std::move(upload));
				else
					++outcome.skipped;
			}

			PaletteHubProtocol::AddResult result;

			if (!uploads.empty() && !client.AddToPack(token, pack.id, uploads, result, outcome.error))
				return;

			outcome.added += result.added;
			outcome.skipped += result.skipped;
			outcome.sent = static_cast<int>(end);
			progress.done = outcome.sent;
		}

		LOG("palette hub: pack %s got %llu palette(s), %llu skipped", pack.id.c_str(),
			static_cast<unsigned long long>(outcome.added), static_cast<unsigned long long>(outcome.skipped));
		outcome.ok = true;
		PaletteHubSession::RefreshQuota(client, token);
	});

	if (start == Job::Start::NoSteam)
		m_startError = PaletteHubMessages::NoSteam();
}

void PalettePackPublisher::TakeOutcome()
{
	Outcome outcome;

	if (!m_job.Take(outcome))
		return;

	if (outcome.error.code == PaletteHubMessages::kUnauthorized)
		PaletteHubSession::Forget();

	m_result = std::move(outcome);
	m_hasResult = true;
}

void PalettePackPublisher::DrawButton(const std::vector<PaletteCatalog::Character>& characters,
	PaletteThumbnails& thumbnails, CharaArtThumbnails& portraits, int suggestedPack)
{
	TakeOutcome();

	ImGui::BeginDisabled(characters.empty());

	if (ImGui::Button(TrLabel("Publish a pack...")))
	{
		if (!m_job.IsBusy())
		{
			m_hasResult = false;
			m_localSavedNotice.clear();
			m_credit.Clear();

			if (suggestedPack >= 0 && suggestedPack < PaletteLocalPacks::Count())
				ApplySavedPack(suggestedPack, characters);
		}

		ImGui::OpenPopup(kPopup);
	}

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Shares many of your palettes at once, grouped as one pack in the Online tab."));

	DrawPopup(characters, thumbnails, portraits);
}

void PalettePackPublisher::DrawPopup(const std::vector<PaletteCatalog::Character>& characters,
	PaletteThumbnails& thumbnails, CharaArtThumbnails& portraits)
{
	const std::string title = std::string(Tr("Publish a pack")) + kPopup;
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * 0.90f, Ui::Scaled(kFormWidth));

	ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Appearing);

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	if (m_job.IsBusy())
		DrawProgress();
	else if (m_hasResult)
		DrawResult();
	else
		DrawForm(characters, thumbnails, portraits);

	ImGui::EndPopup();
}

void PalettePackPublisher::DrawSavedPackBar(const std::vector<PaletteCatalog::Character>& characters, int selectedCount)
{
	if (m_sourcePack >= PaletteLocalPacks::Count())
		m_sourcePack = -1;

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(Tr("Saved pack"));
	ImGui::SameLine();

	const PaletteLocalPacks::Pack* const current = PaletteLocalPacks::At(m_sourcePack);
	const std::string preview = current != nullptr
		? current->name + " (" + std::to_string(PaletteLocalPacks::CountExisting(m_sourcePack, characters)) + ")"
		: std::string(Tr("Custom selection"));

	Ui::SetItemWidth(kSavedPackWidth);

	if (ImGui::BeginCombo("##savedpack", preview.c_str()))
	{
		if (ImGui::Selectable(Tr("Custom selection"), m_sourcePack < 0))
			m_sourcePack = -1;

		for (int i = 0; i < PaletteLocalPacks::Count(); ++i)
		{
			const PaletteLocalPacks::Pack* const pack = PaletteLocalPacks::At(i);
			const std::string label = pack->name + " (" +
				std::to_string(PaletteLocalPacks::CountExisting(i, characters)) + ")";
			const bool selected = i == m_sourcePack;

			ImGui::PushID(i);

			if (ImGui::Selectable(label.c_str(), selected))
				ApplySavedPack(i, characters);

			if (selected)
				ImGui::SetItemDefaultFocus();

			ImGui::PopID();
		}

		ImGui::EndCombo();
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(m_name[0] == '\0' || selectedCount == 0);

	if (ImGui::Button(TrLabel("Save as local pack")))
		SaveCurrentAsLocalPack(characters);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Saves this palette selection locally so you can filter or publish it later."));
}

void PalettePackPublisher::DrawForm(const std::vector<PaletteCatalog::Character>& characters,
	PaletteThumbnails& thumbnails, CharaArtThumbnails& portraits)
{
	int selectedCharas = 0;
	const int count = SelectedCount(characters, &selectedCharas);

	DrawSavedPackBar(characters, count);
	ImGui::Spacing();

	if (ImGui::BeginTable("##packmeta", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX))
	{
		ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, kNameShare);
		ImGui::TableSetupColumn("description", ImGuiTableColumnFlags_WidthStretch, 1.0f - kNameShare);
		ImGui::TableNextRow();

		ImGui::TableSetColumnIndex(0);
		ImGui::TextUnformatted(Tr("Pack name"));
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##packname", m_name, sizeof(m_name));

		ImGui::TableSetColumnIndex(1);
		ImGui::TextUnformatted(Tr("Description"));
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##packdescription", m_description, sizeof(m_description));

		ImGui::EndTable();
	}

	ImGui::Spacing();
	m_credit.Draw();
	ImGui::Spacing();
	EnsureFocusedCharacter(characters);

	const float bodyHeight = Ui::Scaled(kBodyHeight);
	const float sidebarWidth = Ui::Scaled(kSidebarWidth);

	DrawCharacterColumn(characters, portraits, sidebarWidth, bodyHeight);
	ImGui::SameLine();

	const PaletteCatalog::Character* focused = nullptr;

	for (const PaletteCatalog::Character& character : characters)
	{
		if (character.chara == m_focusedChara)
		{
			focused = &character;
			break;
		}
	}

	DrawPaletteColumn(focused, thumbnails, bodyHeight);

	ImGui::Spacing();

	const bool tooMany = count > static_cast<int>(PaletteHubProtocol::kMaxPackPalettes);

	if (tooMany)
		UiText::Warn("%s", Tr("A pack holds up to 500 palettes. Pick fewer palettes."));
	else
		ImGui::TextDisabled("%s", TrFormat("%d palette(s) across %d character(s) will be published.", count, selectedCharas).c_str());

	if (!m_localSavedNotice.empty())
		ImGui::TextColored(kIncludedAccent, "%s", m_localSavedNotice.c_str());

	const std::string quota = PaletteHubMessages::QuotaText();

	if (!quota.empty())
		ImGui::TextDisabled("%s", quota.c_str());

	if (!m_startError.empty())
		UiText::Warn("%s", m_startError.c_str());

	ImGui::Spacing();
	ImGui::BeginDisabled(m_name[0] == '\0' || count == 0 || tooMany);

	if (ImGui::Button(TrLabel("Publish")))
		StartPublish(characters);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && m_name[0] == '\0')
		ImGui::SetTooltip("%s", Tr("Give the pack a name first."));

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();
}

void PalettePackPublisher::DrawCharacterThumb(const PaletteCatalog::Character& character,
	CharaArtThumbnails& portraits, const ImVec2& box)
{
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + box.x, corner.y + box.y);
	const float rounding = Ui::Scaled(kRounding);

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, rounding);

	if (portraits.Draw(draw, character.chara, corner, box, false))
	{
		draw->AddRect(corner, bottomRight, ImGui::GetColorU32(ModStyle::kCardEdge), rounding);
		ImGui::Dummy(box);
		return;
	}

	draw->AddRectFilled(corner, bottomRight, ImGui::GetColorU32(kPlaceholderFill), rounding);

	const std::string initials = MusicAlbums::Initials(character.name);
	const ImVec2 size = ImGui::CalcTextSize(initials.c_str());
	draw->AddText(ImVec2(corner.x + (box.x - size.x) * 0.5f, corner.y + (box.y - size.y) * 0.5f),
		ImGui::GetColorU32(ImGuiCol_TextDisabled), initials.c_str());
	ImGui::Dummy(box);
}

void PalettePackPublisher::DrawCharacterColumn(const std::vector<PaletteCatalog::Character>& characters,
	CharaArtThumbnails& portraits, float width, float height)
{
	if (!ImGui::BeginChild("##packcharas", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##packfilter", Tr("Search palettes or characters"), m_filter, sizeof(m_filter));

	if (ImGui::SmallButton(TrLabel("Select all")))
		SetVisibleIncluded(characters, true);

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Select none")))
		SetVisibleIncluded(characters, false);

	ImGui::Separator();

	const ImVec2 thumb = Ui::Scaled(kThumbWidth, kThumbHeight);
	const float rowPadding = Ui::Scaled(kRowPadding);
	const float textGap = Ui::Scaled(kRowTextGap);
	const float lineHeight = ImGui::GetTextLineHeight();
	const float textBlockHeight = lineHeight * 2.0f + textGap;
	const float rowHeight = (std::max)(thumb.y, textBlockHeight) + rowPadding * 2.0f;
	const float checkSize = ImGui::GetFrameHeight();
	const float checkOffset = (rowHeight - checkSize) * 0.5f;
	const float thumbOffset = (rowHeight - thumb.y) * 0.5f;
	const float textOffset = (rowHeight - textBlockHeight) * 0.5f;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	bool anyVisible = false;

	for (const PaletteCatalog::Character& character : characters)
	{
		int visibleCount = 0;
		int visibleSelected = 0;

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			if (!MatchesFilter(character, palette, m_filter))
				continue;

			++visibleCount;

			if (IsIncluded(character.chara, palette.file))
				++visibleSelected;
		}

		if (visibleCount == 0)
			continue;

		anyVisible = true;
		const bool allSelected = visibleSelected == visibleCount;
		const bool mixed = visibleSelected > 0 && visibleSelected < visibleCount;
		const bool focused = character.chara == m_focusedChara;

		ImGui::PushID(character.chara);

		const float rowX = ImGui::GetCursorPosX();
		const float rowY = ImGui::GetCursorPosY();

		if (ListRow::Begin(focused, rowHeight))
			m_focusedChara = character.chara;

		const float checkX = rowX + rowPadding;
		const float thumbX = checkX + checkSize + spacing;
		const float textX = thumbX + thumb.x + spacing;

		if (mixed)
			ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);

		ImGui::SetCursorPos(ImVec2(checkX, rowY + checkOffset));

		bool checked = allSelected;

		if (ImGui::Checkbox("##all", &checked))
		{
			for (const PaletteCatalog::Palette& palette : character.palettes)
			{
				if (MatchesFilter(character, palette, m_filter))
					SetIncluded(character.chara, palette.file, checked);
			}

			m_focusedChara = character.chara;
		}

		if (mixed)
			ImGui::PopItemFlag();

		ImGui::SetCursorPos(ImVec2(thumbX, rowY + thumbOffset));
		DrawCharacterThumb(character, portraits, thumb);

		ImGui::SetCursorPos(ImVec2(textX, rowY + textOffset));
		ImGui::TextUnformatted(character.name.c_str());

		const std::string countText = std::to_string(visibleSelected) + "/" + std::to_string(visibleCount);
		ImGui::SetCursorPos(ImVec2(textX, rowY + textOffset + lineHeight + textGap));

		if (visibleSelected > 0)
			ImGui::TextColored(kIncludedAccent, "%s", countText.c_str());
		else
			ImGui::TextDisabled("%s", countText.c_str());

		ImGui::SetCursorPos(ImVec2(rowX, rowY + rowHeight));
		ImGui::Dummy(ImVec2(0.0f, 0.0f));
		ImGui::PopID();
	}

	if (!anyVisible)
		ImGui::TextDisabled("%s", Tr("No palettes match the current filter."));

	ImGui::EndChild();
}

void PalettePackPublisher::DrawPaletteColumn(const PaletteCatalog::Character* focused,
	PaletteThumbnails& thumbnails, float height)
{
	if (!ImGui::BeginChild("##packpalettes", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	if (focused == nullptr)
	{
		ImGui::TextDisabled("%s", Tr("Pick a character on the left."));
		ImGui::EndChild();
		return;
	}

	std::vector<const PaletteCatalog::Palette*> visible;
	int selectedCount = 0;

	for (const PaletteCatalog::Palette& palette : focused->palettes)
	{
		if (!MatchesFilter(*focused, palette, m_filter))
			continue;

		visible.push_back(&palette);

		if (IsIncluded(focused->chara, palette.file))
			++selectedCount;
	}

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(focused->name.c_str());
	ImGui::SameLine();
	ImGui::TextDisabled("(%d/%d)", selectedCount, static_cast<int>(visible.size()));
	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("All##chara")))
	{
		for (const PaletteCatalog::Palette* palette : visible)
			SetIncluded(focused->chara, palette->file, true);
	}

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("None##chara")))
	{
		for (const PaletteCatalog::Palette* palette : visible)
			SetIncluded(focused->chara, palette->file, false);
	}

	ImGui::Separator();

	const ImVec2 cell = PaletteCardFace::CellSize();
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const int fits = static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cell.x + spacing));
	const int columns = fits > 0 ? fits : 1;
	ImDrawList* const draw = ImGui::GetWindowDrawList();

	for (int index = 0; index < static_cast<int>(visible.size()); ++index)
	{
		const PaletteCatalog::Palette& palette = *visible[index];

		if (index % columns != 0)
			ImGui::SameLine();

		const bool included = IsIncluded(focused->chara, palette.file);

		ImGui::PushID(index);
		const ImVec2 corner = ImGui::GetCursorScreenPos();
		const ImVec2 end(corner.x + cell.x, corner.y + cell.y);

		if (ImGui::InvisibleButton("card", cell))
			SetIncluded(focused->chara, palette.file, !included);

		const bool hovered = ImGui::IsItemHovered();
		const ImGuiCol highlight = included ? ImGuiCol_Header
			: hovered ? ImGuiCol_HeaderHovered : PaletteCardFace::kNoHighlight;

		const PaletteCardFace::Picture picture = PaletteCardFace::Draw(draw, thumbnails, focused->chara,
			palette.colours.data(), palette.title.c_str(), corner, cell, highlight);

		if (included)
		{
			draw->AddRect(corner, end, kIncludedOutline, Ui::Scaled(kRounding), Ui::Scaled(kSelectedBorder));
			DrawCheckBadge(draw, picture.corner, picture.side);
		}
		else
		{
			draw->AddRectFilled(picture.corner, picture.end, kDimOverlay);
		}

		ImGui::PopID();
	}

	ImGui::EndChild();
}

void PalettePackPublisher::DrawProgress()
{
	const PaletteHubProgress& progress = m_job.Progress();
	const int total = progress.total.load();
	const int done = progress.done.load();
	const float fraction = total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.0f;

	ImGui::TextUnformatted(TrFormat("Publishing %d of %d...", done, total).c_str());
	ImGui::ProgressBar(fraction, ImVec2(Ui::Scaled(420.0f), 0.0f));

	ImGui::BeginDisabled(progress.cancel.load());

	if (ImGui::Button(TrLabel("Stop")))
		m_job.RequestCancel();

	ImGui::EndDisabled();
}

std::string PalettePackPublisher::ResultText() const
{
	const int added = static_cast<int>(m_result.added);
	const int skipped = static_cast<int>(m_result.skipped);

	if (!m_result.ok && added == 0)
		return PaletteHubMessages::Describe(m_result.error);

	if (!m_result.ok)
	{
		return TrFormat("Stopped after %d of %d palettes: %s", m_result.sent, m_result.total,
			PaletteHubMessages::Describe(m_result.error));
	}

	if (m_result.cancelled)
		return TrFormat("Stopped. %d palette(s) were published.", added);

	if (skipped > 0)
		return TrFormat("Pack published with %d palette(s). %d were already online or could not be read.", added, skipped);

	return TrFormat("Pack published with %d palette(s).", added);
}

void PalettePackPublisher::DrawResult()
{
	const std::string text = ResultText();

	if (m_result.ok)
		ImGui::TextWrapped("%s", text.c_str());
	else
		UiText::Warn("%s", text.c_str());

	if (ImGui::Button(TrLabel("Close")))
	{
		m_hasResult = false;
		ImGui::CloseCurrentPopup();
	}
}
