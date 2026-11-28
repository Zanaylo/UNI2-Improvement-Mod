#include "Overlay/Windows/ReplaysWindow.h"

#include "Core/Config/Settings.h"
#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Game/Lobby/SteamNames.h"
#include "Game/Patches/GamePatches.h"
#include "Game/Tables/CharaTables.h"
#include "Overlay/Hud/NotificationBar.h"
#include "Overlay/Widgets/BoldText.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr float kScreenShare = 0.85f;
constexpr float kWidest = 1440.0f;
constexpr float kTallest = 880.0f;
constexpr float kSmallestWidth = 760.0f;
constexpr float kSmallestHeight = 480.0f;
constexpr float kThumbWidth = 52.0f;
constexpr float kThumbHeight = 38.0f;
constexpr float kRowPaddingY = 6.0f;
constexpr float kRounding = 4.0f;
constexpr float kFilterInputWidth = 155.0f;
constexpr float kFilterCharaWidth = 150.0f;
constexpr float kTableMinHeight = 200.0f;
constexpr size_t kHeadersPerFrame = 24;

constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);
constexpr ImU32 kWinBg = IM_COL32(0x10, 0x6b, 0x4b, 210);
constexpr ImU32 kWinEdge = IM_COL32(0x34, 0xd3, 0x99, 220);
constexpr ImU32 kWinText = IM_COL32(0xa7, 0xf3, 0xd0, 255);

const char* const kShortNames[] = {
	"HYD", "LIN", "WAL", "CAR", "ORI", "GOR", "MER", "VAT", "SET",
	"YUZ", "HIL", "ELT", "NAN", "BYA", "AKA", "CHA", "WAG", "ENK",
	"LON", "TSU", "UZU", "MIK", "KAG", "KUO", "PHO", "OGR", "IZU",
	"ZOH"
};

int CharaFromCode(const std::string& code)
{
	const int count = static_cast<int>(sizeof(kShortNames) / sizeof(kShortNames[0]));

	for (int i = 0; i < count; ++i)
	{
		if (_stricmp(kShortNames[i], code.c_str()) == 0)
			return i;
	}

	return -1;
}

bool ContainsNoCase(const std::string& text, const char* needle)
{
	if (needle == nullptr || needle[0] == '\0')
		return true;

	const auto fold = [](char c) { return static_cast<char>(tolower(static_cast<unsigned char>(c))); };

	const size_t length = strlen(needle);
	if (length > text.size())
		return false;

	for (size_t at = 0; at + length <= text.size(); ++at)
	{
		size_t i = 0;
		while (i < length && fold(text[at + i]) == fold(needle[i]))
			++i;

		if (i == length)
			return true;
	}

	return false;
}

void ParseSideToken(const std::string& token, std::string& outName, int& outChara)
{
	const size_t open = token.rfind('(');
	const size_t close = token.rfind(')');

	if (open != std::string::npos && close != std::string::npos && close > open + 1)
	{
		outName = token.substr(0, open);
		outChara = CharaFromCode(token.substr(open + 1, close - open - 1));
		return;
	}

	outName = token;
	outChara = -1;
}

void ParseFileNameFallback(const std::string& file, SYSTEMTIME& outTime, bool& outHasTime,
	int& outMatchNumber, std::string outPlayer[2], int outChara[2])
{
	outHasTime = false;
	outMatchNumber = 0;
	outPlayer[0].clear();
	outPlayer[1].clear();
	outChara[0] = -1;
	outChara[1] = -1;

	unsigned year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0, matchNo = 0;
	int consumed = 0;

	if (sscanf_s(file.c_str(), "%4u%2u%2u-%2u%2u%2u_%3u_%n",
		&year, &month, &day, &hour, &minute, &second, &matchNo, &consumed) >= 7)
	{
		outTime = {};
		outTime.wYear = static_cast<WORD>(year);
		outTime.wMonth = static_cast<WORD>(month);
		outTime.wDay = static_cast<WORD>(day);
		outTime.wHour = static_cast<WORD>(hour);
		outTime.wMinute = static_cast<WORD>(minute);
		outTime.wSecond = static_cast<WORD>(second);
		outHasTime = year >= 2000 && month >= 1 && month <= 12 && day >= 1 && day <= 31;
		outMatchNumber = static_cast<int>(matchNo);
	}

	std::string stem = consumed > 0 && static_cast<size_t>(consumed) < file.size()
		? file.substr(static_cast<size_t>(consumed))
		: file;

	const size_t dot = stem.rfind('.');
	if (dot != std::string::npos)
		stem.resize(dot);

	const size_t vs = stem.find("_vs_");
	if (vs == std::string::npos)
	{
		outPlayer[0] = stem;
		return;
	}

	ParseSideToken(stem.substr(0, vs), outPlayer[0], outChara[0]);
	ParseSideToken(stem.substr(vs + 4), outPlayer[1], outChara[1]);
}

const char* CharacterLabel(int chara)
{
	if (chara < 0 || chara >= CharaTables::GetCharaCount())
		return "-";

	const char* const name = CharaTables::Name(chara);
	return name != nullptr ? name : "-";
}

void DrawInitials(ImDrawList* draw, const ImVec2& min, const ImVec2& max, int chara)
{
	const char* const name = CharacterLabel(chara);
	char badge[4] = { name[0], name[0] != '\0' ? name[1] : '\0', '\0' };

	if (badge[0] == '\0' || badge[0] == '-')
	{
		badge[0] = '?';
		badge[1] = '\0';
	}

	const ImVec2 size = ImGui::CalcTextSize(badge);
	const ImVec2 pos(
		min.x + (max.x - min.x - size.x) * 0.5f,
		min.y + (max.y - min.y - size.y) * 0.5f);

	draw->AddText(pos, ImGui::GetColorU32(ModStyle::kMuted), badge);
}

void DrawWinBadge(ImDrawList* draw, const ImVec2& pos)
{
	const char* const label = Tr("WIN");
	const ImVec2 textSize = ImGui::CalcTextSize(label);
	const float padX = Ui::Scaled(5.0f);
	const float padY = Ui::Scaled(1.0f);
	const ImVec2 bottomRight(pos.x + textSize.x + padX * 2.0f, pos.y + textSize.y + padY * 2.0f);

	draw->AddRectFilled(pos, bottomRight, kWinBg, Ui::Scaled(3.0f));
	draw->AddRect(pos, bottomRight, kWinEdge, Ui::Scaled(3.0f));
	draw->AddText(ImVec2(pos.x + padX, pos.y + padY), kWinText, label);
}

}

ReplaysWindow::ReplaysWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags)
	: IWindow(title, closable, windowFlags)
{
}

void ReplaysWindow::BeforeDraw()
{
	const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
	const float width = (std::min)(screen.x * kScreenShare, Ui::Scaled(kWidest));
	const float height = (std::min)(screen.y * kScreenShare, Ui::Scaled(kTallest));

	ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(Ui::Scaled(kSmallestWidth, kSmallestHeight), ImVec2(FLT_MAX, FLT_MAX));
}

void ReplaysWindow::OnClosed()
{
	m_portraits.Release();
}

void ReplaysWindow::SyncFiles()
{
	const int revision = ReplayFiles::FilesRevision();

	if (revision == m_revision)
		return;

	m_revision = revision;
	m_entries.clear();
	m_parsed = 0;
	m_filterDirty = true;

	const std::string folder = ReplayFiles::GetFolder();
	const std::vector<std::string>& files = ReplayFiles::ListFiles();
	m_entries.reserve(files.size());

	for (const std::string& file : files)
	{
		Entry entry;
		entry.file = file;
		entry.path = folder + file;
		ParseFileNameFallback(file, entry.time, entry.hasTime, entry.matchNumber, entry.player, entry.chara);
		m_entries.push_back(std::move(entry));
	}
}

void ReplaysWindow::ParsePendingHeaders()
{
	if (m_parsed >= m_entries.size())
		return;

	const size_t stop = (std::min)(m_entries.size(), m_parsed + kHeadersPerFrame);

	for (; m_parsed < stop; ++m_parsed)
	{
		Entry& entry = m_entries[m_parsed];
		ReplayFiles::Info info;
		uint64_t bytes = 0;

		if (ReplayFiles::ReadFileInfo(entry.path, info, &bytes))
		{
			entry.fileBytes = bytes;

			if (info.used)
			{
				entry.time = info.time;
				entry.hasTime = true;
				entry.version = info.version;
				entry.winner = info.winner;
				entry.locked = info.locked;

				for (int side = 0; side < 2; ++side)
				{
					entry.chara[side] = info.chara[side];
					const std::string resolved = ReplayFiles::PlayerName(info, side);

					if (!resolved.empty())
						entry.player[side] = resolved;
				}
			}
		}

		entry.headerRead = true;
	}

	m_filterDirty = true;
}

bool ReplaysWindow::SideMatches(const Entry& entry, int side, const char* nameNeedle, int charaFilter) const
{
	if (charaFilter >= 0 && entry.chara[side] != charaFilter)
		return false;

	if (nameNeedle[0] == '\0')
		return true;

	return ContainsNoCase(entry.player[side], nameNeedle) ||
		ContainsNoCase(CharacterLabel(entry.chara[side]), nameNeedle);
}

bool ReplaysWindow::MatchesFilter(const Entry& entry) const
{
	const bool hasA = m_playerA[0] != '\0' || m_charaA >= 0;
	const bool hasB = m_playerB[0] != '\0' || m_charaB >= 0;

	if (!hasA && !hasB)
		return true;

	const bool direct = SideMatches(entry, 0, m_playerA, m_charaA) &&
		SideMatches(entry, 1, m_playerB, m_charaB);

	if (direct)
		return true;

	return SideMatches(entry, 0, m_playerB, m_charaB) &&
		SideMatches(entry, 1, m_playerA, m_charaA);
}

void ReplaysWindow::RebuildFilter()
{
	if (!m_filterDirty)
		return;

	m_filterDirty = false;
	m_visible.clear();
	m_visible.reserve(m_entries.size());

	for (int i = 0; i < static_cast<int>(m_entries.size()); ++i)
	{
		if (MatchesFilter(m_entries[i]))
			m_visible.push_back(i);
	}
}

void ReplaysWindow::Draw()
{
	m_portraits.BeginFrame();
	SyncFiles();
	ParsePendingHeaders();
	RebuildFilter();

	DrawToolbar();
	DrawPatchWarning();
	DrawAccounts();

	ImGui::Separator();
	DrawFilterBar();
	ImGui::Spacing();

	const float footerLines = ReplayFiles::GetStatus()[0] != '\0' ? 3.5f : 2.5f;
	const float footerHeight = ImGui::GetTextLineHeightWithSpacing() * footerLines +
		ImGui::GetStyle().ItemSpacing.y * 2.0f;
	const float tableHeight = (std::max)(Ui::Scaled(kTableMinHeight),
		ImGui::GetContentRegionAvail().y - footerHeight);

	DrawTable(tableHeight);
	ImGui::Spacing();
	DrawFooter();
}

void ReplaysWindow::DrawToolbar()
{
	const bool readable = ReplayFiles::IsAvailable();
	bool automatic = ReplayFiles::GetAutoExport();

	if (ImGui::Checkbox(TrLabel("Save each new replay to a file"), &automatic))
	{
		ReplayFiles::SetAutoExport(automatic);
		Settings::SaveInt("Replays", "AutoExport", automatic ? 1 : 0);
	}

	ImGui::SameLine();
	UiText::Help("Each new replay is saved to UNI2-IM\\Replays as a separate file, so you can "
		"share a single match. Files are named after the two players, or P1 and P2 when Steam "
		"cannot find a name. Press Export all to also save the replays already in REP-DATA.");

	ImGui::SameLine();
	ImGui::BeginDisabled(!readable);

	if (ImGui::Button(TrLabel("Export all")))
	{
		std::string error;
		ReplayFiles::ExportAll(error);
	}

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", Tr("Anything already in the folder is left alone."));

	ImGui::EndDisabled();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Open folder")))
		ShellOpen::Open(ReplayFiles::GetFolder());

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Refresh")))
		ReplayFiles::Refresh();
}

void ReplaysWindow::DrawPatchWarning()
{
	const int wanted = GamePatches::ReplayWanted();

	if (wanted < 0 || GamePatches::TablesAgreeWith(wanted))
		return;

	const GamePatches::Patch* const needs = GamePatches::Get(wanted);

	if (needs == nullptr)
		return;

	UiText::Warn("The last replay needs %s. Watch loads it for you and plays.",
		needs->name.c_str());
}

void ReplaysWindow::DrawAccounts()
{
	const int accounts = ReplayFiles::AccountCount();

	if (accounts < 2)
		return;

	const int selected = ReplayFiles::SelectedAccount();

	Ui::SetItemWidth(300.0f);

	if (ImGui::BeginCombo(TrLabel("Save folder"), ReplayFiles::AccountLabel(selected).c_str()))
	{
		for (int i = 0; i < accounts; ++i)
		{
			if (ImGui::Selectable(ReplayFiles::AccountLabel(i).c_str(), i == selected))
				ReplayFiles::SelectAccount(i);
		}

		ImGui::EndCombo();
	}

	UiText::Help("This install has saves from more than one Steam account. Export all uses the one "
		"picked here. Other accounts are read only, and loading a file into the replay list always "
		"writes to yours.");

	if (!ReplayFiles::IsSignedInAccount())
	{
		UiText::Warn("Reading another account's replays. Nothing is written to it, and new matches "
			"still save to yours.");
	}
}

void ReplaysWindow::DrawCharaFilter(const char* id, int& selected)
{
	const char* const preview = selected < 0 ? Tr("Any character") : CharacterLabel(selected);
	const int count = CharaTables::GetCharaCount();

	ImGui::SetNextItemWidth(Ui::Scaled(kFilterCharaWidth));

	if (ImGui::BeginCombo(id, preview))
	{
		if (ImGui::Selectable(Tr("Any character"), selected < 0))
		{
			selected = -1;
			m_filterDirty = true;
		}

		for (int chara = 0; chara < count; ++chara)
		{
			const bool isSelected = selected == chara;

			if (ImGui::Selectable(CharacterLabel(chara), isSelected))
			{
				selected = chara;
				m_filterDirty = true;
			}

			ComboNav::KeepSelectedInView(isSelected);
		}

		ImGui::EndCombo();
	}

	const int steps = ComboNav::WheelSteps();
	if (steps != 0)
	{
		const int next = (std::max)(-1, (std::min)(count - 1, selected + steps));

		if (next != selected)
		{
			selected = next;
			m_filterDirty = true;
		}
	}
}

void ReplaysWindow::DrawFilterBar()
{
	ImGui::SetNextItemWidth(Ui::Scaled(kFilterInputWidth));
	if (ImGui::InputTextWithHint("##playerA", Tr("Player"), m_playerA, sizeof(m_playerA)))
		m_filterDirty = true;

	ImGui::SameLine();
	DrawCharaFilter("##charaA", m_charaA);

	ImGui::SameLine();
	UiText::Muted("vs");

	ImGui::SameLine();
	ImGui::SetNextItemWidth(Ui::Scaled(kFilterInputWidth));
	if (ImGui::InputTextWithHint("##playerB", Tr("Opponent"), m_playerB, sizeof(m_playerB)))
		m_filterDirty = true;

	ImGui::SameLine();
	DrawCharaFilter("##charaB", m_charaB);

	const bool filtering = m_playerA[0] != '\0' || m_playerB[0] != '\0' ||
		m_charaA >= 0 || m_charaB >= 0;

	if (filtering)
	{
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Clear")))
		{
			m_playerA[0] = '\0';
			m_playerB[0] = '\0';
			m_charaA = -1;
			m_charaB = -1;
			m_filterDirty = true;
		}
	}

	ImGui::SameLine();

	const int total = static_cast<int>(m_entries.size());
	const int shown = static_cast<int>(m_visible.size());

	if (shown == total)
		UiText::Muted("%d replays", total);
	else
		UiText::Muted("%d of %d replays", shown, total);

	if (m_parsed < m_entries.size())
	{
		ImGui::SameLine();
		UiText::Muted("(%zu/%zu)", m_parsed, m_entries.size());
	}
}

void ReplaysWindow::DrawPlayerCell(int chara, const std::string& name, bool winner, bool faceLeft)
{
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 box = Ui::Scaled(kThumbWidth, kThumbHeight);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + box.x, corner.y + box.y);

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, Ui::Scaled(kRounding));

	if (!m_portraits.Draw(draw, chara, corner, box, faceLeft))
		DrawInitials(draw, corner, bottomRight, chara);

	draw->AddRect(corner, bottomRight,
		ImGui::GetColorU32(winner ? ModStyle::kAccent : ModStyle::kCardEdge),
		Ui::Scaled(kRounding));

	ImGui::Dummy(box);
	ImGui::SameLine(0.0f, Ui::Scaled(8.0f));
	ImGui::BeginGroup();

	const char* const shownName = name.empty() ? "-" : name.c_str();
	const ImVec2 namePos = ImGui::GetCursorScreenPos();
	BoldText::Draw(draw, namePos, ImGui::GetColorU32(ModStyle::kText), shownName);

	const ImVec2 nameSize = BoldText::Size(shownName);
	ImGui::Dummy(nameSize);

	if (winner)
		DrawWinBadge(draw, ImVec2(namePos.x + nameSize.x + Ui::Scaled(6.0f), namePos.y - Ui::Scaled(1.0f)));

	UiText::Muted("%s", CharacterLabel(chara));
	ImGui::EndGroup();
}

void ReplaysWindow::DrawRow(const Entry& entry, int rowIndex, bool canPlay, bool readable)
{
	const float rowHeight = Ui::Scaled(kThumbHeight) + Ui::Scaled(kRowPaddingY) * 2.0f;

	ImGui::PushID(rowIndex);
	ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);

	ImGui::TableNextColumn();

	if (entry.hasTime)
	{
		ImGui::Text("%02u/%02u/%04u", entry.time.wDay, entry.time.wMonth, entry.time.wYear);
		UiText::Muted("%02u:%02u:%02u", entry.time.wHour, entry.time.wMinute, entry.time.wSecond);
	}
	else
	{
		UiText::Muted("-");
	}

	ImGui::TableNextColumn();
	DrawPlayerCell(entry.chara[0], entry.player[0], entry.winner == 0, false);

	ImGui::TableNextColumn();
	UiText::Muted("vs");

	ImGui::TableNextColumn();
	DrawPlayerCell(entry.chara[1], entry.player[1], entry.winner == 1, true);

	ImGui::TableNextColumn();

	if (entry.matchNumber > 0 && entry.version > 0)
		ImGui::Text("#%03d  v%d", entry.matchNumber, entry.version);
	else if (entry.version > 0)
		ImGui::Text("v%d", entry.version);
	else if (entry.matchNumber > 0)
		ImGui::Text("#%03d", entry.matchNumber);
	else
		UiText::Muted("-");

	if (entry.fileBytes > 0)
	{
		const unsigned kb = static_cast<unsigned>((entry.fileBytes + 1023) / 1024);

		if (entry.locked)
			UiText::Good("%u KB  [%s]", kb, Tr("Protected"));
		else
			UiText::Muted("%u KB", kb);
	}
	else if (entry.locked)
	{
		UiText::Good("[%s]", Tr("Protected"));
	}

	ImGui::TableNextColumn();

	ImGui::BeginDisabled(!canPlay);

	if (ImGui::Button(TrLabel("Watch")))
		StartReplay(entry.path);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", Tr(canPlay
			? "Plays this file right away, the same way the game's Replay list does, with "
			  "both player names. It does not use a slot or change REP-DATA."
			: "Not while a match is running."));
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!readable);

	if (ImGui::SmallButton(TrLabel("Load")))
		ImportReplay(entry.path);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", Tr("Writes it over the oldest unprotected slot. It shows up in the Replay "
			"screen under its date. Protect any replay you want to keep first."));
	}

	if (ImGui::BeginPopupContextItem("##replayrow"))
	{
		if (ImGui::MenuItem(TrLabel("Watch"), nullptr, false, canPlay))
			StartReplay(entry.path);

		if (ImGui::MenuItem(TrLabel("Load into the game's replay list"), nullptr, false, readable))
			ImportReplay(entry.path);

		ImGui::Separator();

		if (ImGui::MenuItem(TrLabel("Open folder")))
			ShellOpen::Open(ReplayFiles::GetFolder());

		ImGui::EndPopup();
	}

	ImGui::PopID();
}

void ReplaysWindow::DrawTable(float height)
{
	if (m_entries.empty())
	{
		if (ImGui::BeginChild("##emptyreplays", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
			UiText::Muted("No replay files yet.");

		ImGui::EndChild();
		return;
	}

	if (m_visible.empty())
	{
		if (ImGui::BeginChild("##nomatchreplays", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
			UiText::Muted("No replays match the current filters.");

		ImGui::EndChild();
		return;
	}

	const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
		ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;

	if (!ImGui::BeginTable("##replaysTable", 6, flags, ImVec2(0.0f, height)))
		return;

	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn(Tr("Date"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(112.0f));
	ImGui::TableSetupColumn(Tr("Player 1"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(26.0f));
	ImGui::TableSetupColumn(Tr("Player 2"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
	ImGui::TableSetupColumn(Tr("Info"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(110.0f));
	ImGui::TableSetupColumn(Tr("Actions"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(140.0f));
	ImGui::TableHeadersRow();

	const bool canPlay = ReplayFiles::CanPlay();
	const bool readable = ReplayFiles::IsAvailable();

	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_visible.size()));

	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			DrawRow(m_entries[m_visible[row]], row, canPlay, readable);
	}

	ImGui::EndTable();
}

void ReplaysWindow::DrawFooter()
{
	if (!ReplayFiles::IsAvailable())
	{
		UiText::Muted("Could not read any replays, from the game or from REP-DATA.");
	}
	else
	{
		ImGui::TextDisabled(Tr("%d of %d slots used, replay format version %d%s"),
			ReplayFiles::CountUsed(), ReplayFiles::kSlotCount, ReplayFiles::CurrentVersion(),
			ReplayFiles::IsLive() ? "" : " (read from REP-DATA, loaded files show up after a restart)");
	}

	ImGui::TextDisabled(Tr("Steam names: %s"), SteamNames::GetStatus());

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("%s", Tr("Names are saved in UNI2-IM\\SteamNames.txt and reused every session. If "
			"Steam cannot find a name, it asks again at most once every 20 seconds."));
	}

	if (ReplayFiles::GetStatus()[0] != '\0')
		ImGui::TextDisabled("%s", ReplayFiles::GetStatus());
}

void ReplaysWindow::StartReplay(const std::string& path)
{
	std::string error;

	if (!ReplayFiles::RequestPlayback(path, error))
		NotificationBar::Add("%s", error.c_str());
}

void ReplaysWindow::ImportReplay(const std::string& path)
{
	std::string error;

	if (!ReplayFiles::Import(path, error))
		NotificationBar::Add("%s", error.c_str());
}
