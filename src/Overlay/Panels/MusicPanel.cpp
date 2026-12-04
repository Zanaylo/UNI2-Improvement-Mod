#include "Overlay/Panels/MusicPanel.h"

#include "Game/Audio/BgmCatalog.h"
#include "Game/Audio/BgmControl.h"
#include "Game/Audio/BgmLibrary.h"
#include "Game/Audio/BgmNames.h"
#include "Game/Audio/BgmPicker.h"
#include "Game/Audio/BgmTable.h"
#include "Game/Audio/BgmVolume.h"
#include "Game/Audio/BgmThemes.h"
#include "Game/Tables/CharaTables.h"
#include "Game/Files/ModFiles.h"
#include "Game/Audio/MusicRefresh.h"
#include "Game/Audio/OstImport.h"
#include "Game/Audio/SoundpackEdit.h"
#include "Game/Audio/SoundpackTransfer.h"
#include "Game/Audio/UserMusic.h"
#include "Game/Audio/MusicAlbums.h"
#include "Overlay/Framework/DropRouter.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Core/FileSystem.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char* kDropConsumer = "music";
constexpr int kDropPriority = 20;
constexpr float kComboWidth = 240.0f;
constexpr float kNowPlayingWidth = 160.0f;
constexpr float kNowPlayingHeight = 90.0f;
constexpr float kSoundpackCover = 32.0f;
constexpr float kAlbumListWidth = 320.0f;
constexpr float kTrackAreaLeast = 240.0f;
constexpr int kFooterLines = 2;
constexpr float kMenuSliderWidth = 160.0f;
constexpr char kRulePopup[] = "##rulepopup";

const char* CharacterName(int chara)
{
	if (chara < 0)
		return "-";

	const char* name = CharaTables::Name(chara);
	return name != nullptr ? name : "?";
}

void DescribeTrack(int id, char* out, int size)
{
	char name[192] = {};

	if (!BgmNames::Describe(id, name, sizeof(name)))
	{
		sprintf_s(out, size, "%03d  (empty)", id);
		return;
	}

	if (BgmLibrary::IsLibraryId(id))
	{
		strncpy_s(out, size, name, _TRUNCATE);
		return;
	}

	sprintf_s(out, size, "%03d  %s", id, name);
}

void DescribeScene(int id, char* out, int size)
{
	char name[192] = {};
	const char* role = BgmTable::DescribeSlot(id);

	if (!BgmNames::Describe(id, name, sizeof(name)))
	{
		sprintf_s(out, size, "%03d  %s", id, role[0] != 0 ? role : "(empty)");
		return;
	}

	if (role[0] == 0)
	{
		sprintf_s(out, size, "%03d  %s", id, name);
		return;
	}

	sprintf_s(out, size, "%s: %s", role, name);
}

void DescribeRule(const BgmRules::Rule& rule, char* out, int size)
{
	char track[224] = {};

	if (rule.missingTrack[0] != '\0')
		strncpy_s(track, TrFormat("Track not found: %s", rule.missingTrack).c_str(), _TRUNCATE);
	else
		DescribeTrack(rule.bgm, track, sizeof(track));

	switch (rule.kind)
	{
	case BgmRules::Kind_Matchup:
		sprintf_s(out, size, "%s %s %s  ->  %s", CharacterName(rule.a),
			rule.bothWays ? "vs" : "over", CharacterName(rule.b), track);
		return;
	case BgmRules::Kind_Character:
		sprintf_s(out, size, "%s is in the match  ->  %s", CharacterName(rule.a), track);
		return;
	default:
		break;
	}

	char source[224] = {};
	DescribeScene(rule.a, source, sizeof(source));
	sprintf_s(out, size, "%s  ->  %s", source, track);
}

void Lower(const char* text, char* out, int size)
{
	int i = 0;

	for (; text[i] != 0 && i + 1 < size; ++i)
		out[i] = static_cast<char>(tolower(static_cast<unsigned char>(text[i])));

	out[i] = 0;
}

bool Matches(const char* haystack, const char* needle)
{
	if (needle[0] == 0)
		return true;

	char a[224] = {};
	char b[64] = {};
	Lower(haystack, a, sizeof(a));
	Lower(needle, b, sizeof(b));

	return strstr(a, b) != nullptr;
}

bool IsScene(int id)
{
	return id >= 0 && id < 100 && BgmTable::IsPresent(id);
}

void DescribeEntry(int id, bool sceneOnly, char* out, int size)
{
	if (sceneOnly)
	{
		DescribeScene(id, out, size);
		return;
	}

	DescribeTrack(id, out, size);
}

bool IsSelectable(int id, bool sceneOnly)
{
	return sceneOnly ? IsScene(id) : BgmCatalog::IsListed(id);
}

int StepListed(int from, int steps, bool sceneOnly)
{
	std::vector<int> pool;

	const int total = sceneOnly ? BgmTable::SlotCount() : BgmCatalog::Count();

	for (int index = 0; index < total; ++index)
	{
		const int id = BgmCatalog::IdAt(index);

		if (sceneOnly ? IsScene(id) : BgmCatalog::IsListed(id))
			pool.push_back(id);
	}

	for (size_t i = 0; i < pool.size(); ++i)
	{
		if (pool[i] != from)
			continue;

		const int target = static_cast<int>(i) + steps;

		if (target < 0 || target >= static_cast<int>(pool.size()))
			return from;

		return pool[target];
	}

	return from;
}

}

void MusicPanel::OnClosed()
{
	DropRouter::SetActive(kDropConsumer, false);
	m_jukebox.OnClosed();
}

void MusicPanel::EnsureDropConsumer()
{
	if (m_dropRegistered)
		return;

	m_dropRegistered = true;
	DropRouter::Register({ kDropConsumer, { "mp3", "ogg", "wav" }, false, kDropPriority },
		[this](const std::vector<std::string>& paths) { ImportDropped(paths); });
}

void MusicPanel::ImportDropped(const std::vector<std::string>& paths)
{
	bool added = false;

	for (const std::string& path : paths)
		added = UserMusic::Import(path, m_musicPack, m_musicStatus, sizeof(m_musicStatus)) || added;

	if (added)
		MusicRefresh::Rescan();
}

void MusicPanel::Draw()
{
	EnsureDropConsumer();
	DropRouter::SetActive(kDropConsumer, true);
	m_jukebox.BeginFrame();

	if (!BgmControl::IsHooked())
	{
		UiText::Warn("Music control is not active: %s", BgmControl::GetStatusText());
		return;
	}

	DrawStatus();
	ImGui::Separator();

	if (!ImGui::BeginTabBar("##music"))
		return;

	if (ImGui::BeginTabItem(TrLabel("Jukebox")))
	{
		DrawJukebox();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Soundpacks")))
	{
		DrawSoundpacks();
		ImGui::Separator();
		DrawGetOst();
		ImGui::Separator();
		DrawTransfer();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Add music")))
	{
		DrawMyMusic();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Rules")))
	{
		DrawRules();
		ImGui::Separator();
		DrawRuleEditor();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();
	m_jukebox.DrawPopups();
	DrawRulePopup();
}

void MusicPanel::DrawStatus()
{
	if (BgmControl::IsSuppressed())
	{
		UiText::Warn("The game has BGM switched off, so nothing will play.");
		return;
	}

	const int playing = BgmControl::Current();

	m_jukebox.DrawTrackCover(playing, Ui::Scaled(kNowPlayingWidth, kNowPlayingHeight));
	ImGui::SameLine();
	ImGui::BeginGroup();
	DrawNowPlaying(playing);
	ImGui::EndGroup();
}

void MusicPanel::DrawNowPlaying(int playing)
{
	char playingText[224] = {};

	if (playing >= 0)
		DescribeTrack(playing, playingText, sizeof(playingText));
	else
		sprintf_s(playingText, "silence");

	if (BgmControl::IsPinned())
		UiText::Good("Your pick: %s", playingText);
	else
		ImGui::Text(Tr("Playing: %s"), playingText);

	if (playing >= 0)
		ImGui::TextDisabled("%s", MusicAlbums::Label(BgmLibrary::SourceTag(playing)).c_str());


	ImGui::BeginDisabled(playing < 0);

	if (ImGui::SmallButton(TrLabel("Stop")))
		BgmControl::Stop();

	ImGui::EndDisabled();

	if (BgmControl::IsPinned())
	{
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Give it back")))
			BgmControl::Release();

		UiText::Muted("UNI2's music is on hold until you stop or give it back.");

		if (BgmCatalog::ShuffleEnabled())
			UiText::Muted("The randomizer picks the next screen's music, so your pick ends there.");
	}

	UiText::Muted("Why this one: %s", BgmControl::ReasonText());

	ImGui::Text(Tr("Loaded characters: %s vs %s"), CharacterName(BgmControl::GetCharacter(0)),
		CharacterName(BgmControl::GetCharacter(1)));
}

void MusicPanel::DrawSoundpacks()
{
	const int count = BgmThemes::Count();
	const int active = BgmThemes::ActiveIndex();

	if (count == 0)
	{
		UiText::Muted("No soundpacks installed.");
		UiText::Help("A soundpack is a folder with a theme.ini. The ini names the pack and has a "
			"[Map] section with one 'scene = track' line per track. A track is a vanilla slot "
			"number or the file name of a track in the library folder.");
		ImGui::TextWrapped(Tr("Looked in: %s"), BgmThemes::ThemesPath());

		if (ImGui::Button(TrLabel("Rescan folder")))
			MusicRefresh::Rescan();

		return;
	}

	UiText::Help("Applying a soundpack sets every screen to that game's music. It only changes the "
		"replace rules, so switching is instant and your rules stay.");

	const int apply = DrawSoundpackTable(count, active);

	DrawSoundpackControls(active);

	if (apply >= 0)
		BgmThemes::Apply(apply);
}

bool MusicPanel::DrawSoundpackRow(const BgmThemes::Theme& theme, bool isActive)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	m_jukebox.DrawSoundpackCover(theme, Ui::Scaled(kSoundpackCover));
	ImGui::TableNextColumn();

	if (isActive)
		UiText::Good("%s", theme.name);
	else
		ImGui::TextUnformatted(theme.name);

	if (theme.notes[0] != 0)
		UiText::Muted("%s", theme.notes);

	ImGui::TableNextColumn();

	if (theme.readyCount == theme.entryCount)
		ImGui::Text("%d", theme.entryCount);
	else
		UiText::Warn("%d of %d", theme.readyCount, theme.entryCount);

	ImGui::TableNextColumn();

	ImGui::BeginDisabled(theme.readyCount == 0);

	const bool apply = ImGui::SmallButton(isActive ? "Reapply" : "Apply");

	ImGui::EndDisabled();
	return apply;
}

int MusicPanel::DrawSoundpackTable(int count, int active)
{
	if (!ImGui::BeginTable("##bgmthemes", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp |
		ImGuiTableFlags_ScrollY, ImVec2(0.0f, Ui::Scaled(140.0f))))
	{
		return -1;
	}

	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kSoundpackCover));
	ImGui::TableSetupColumn(Tr("Soundpack"));
	ImGui::TableSetupColumn(Tr("Scenes"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(90.0f));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(90.0f));
	ImGui::TableHeadersRow();

	int apply = -1;

	for (int i = 0; i < count; ++i)
	{
		const BgmThemes::Theme* theme = BgmThemes::Get(i);

		if (theme == nullptr)
			continue;

		ImGui::PushID(i);

		if (DrawSoundpackRow(*theme, i == active))
			apply = i;

		ImGui::PopID();
	}

	ImGui::EndTable();
	return apply;
}

void MusicPanel::DrawSoundpackControls(int active)
{
	if (ImGui::Button(TrLabel("Rescan folder")))
		MusicRefresh::Rescan();

	ImGui::SameLine();

	ImGui::BeginDisabled(active < 0);

	if (ImGui::Button(TrLabel("Back to vanilla")))
		BgmThemes::Clear();

	ImGui::EndDisabled();

	if (ModFiles::Count() == 0)
	{
		UiText::Warn("Mods folder: %s", ModFiles::StatusText());
		return;
	}

	UiText::Muted("Mods folder: %s, %d read so far", ModFiles::StatusText(), ModFiles::Hits());
}

void MusicPanel::DrawMyMusic()
{
	UiText::Muted("Add your music");
	UiText::Help("Pick an MP3, OGG or WAV file. It is copied into the mod and listed in Browse "
		"and in the game's Stage & BGM Select. "
		"Anything that isn't OGG Vorbis is converted, and the copy in Music\\.cache can be deleted "
		"at any time. You can also drop the files on the game window while this window is open.");

	if (!BgmPicker::Active())
		UiText::Warn("Stage & BGM Select: %s", BgmPicker::StatusText());

	Ui::SetItemWidth(kComboWidth);
	ImGui::InputTextWithHint(TrLabel("Folder"), Tr("Folder name"), m_musicPack, IM_ARRAYSIZE(m_musicPack));

	if (ImGui::Button(TrLabel("Import music")))
		m_musicDialog.BeginOpen("Pick the music to add", UserMusic::SupportedFilter());

	ImGui::SameLine();

	bool rescan = ImGui::Button(TrLabel("Rescan music folder"));

	std::string picked;

	if (m_musicDialog.TakeResult(picked))
		rescan = UserMusic::Import(picked, m_musicPack, m_musicStatus, sizeof(m_musicStatus));

	if (rescan)
		MusicRefresh::Rescan();

	if (m_musicStatus[0] != 0)
		UiText::Muted("%s", m_musicStatus);

	RefreshMusicList();

	if (m_music.empty())
	{
		UiText::Muted("Nothing in %s yet.", UserMusic::Root().c_str());
		return;
	}

	DrawMyMusicTable();
}

void MusicPanel::RefreshMusicList()
{
	const int version = UserMusic::Version();

	if (version != m_musicVersion)
	{
		m_music = UserMusic::Snapshot();
		m_musicVersion = version;
	}

	int pending = 0;

	for (const UserMusic::Entry& entry : m_music)
	{
		if (entry.status == UserMusic::Status_Converting)
			++pending;
	}

	if (pending > 0)
		UiText::Warn("Converting %d file(s)...", pending);
}

void MusicPanel::DrawMyMusicRow(const UserMusic::Entry& entry)
{
	ImGui::TableNextRow();

	ImGui::TableNextColumn();
	UiText::Muted("%s", entry.pack.c_str());

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(entry.fileName.c_str());

	ImGui::TableNextColumn();

	if (entry.status == UserMusic::Status_Ready)
		UiText::Good("plays");
	else if (entry.status == UserMusic::Status_Converting)
		UiText::Warn("working");
	else
		UiText::Warn("skipped");

	ImGui::TableNextColumn();

	float loop = static_cast<float>(entry.loopPos);

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputFloat("##loop", &loop, 0.0f, 0.0f, "%.3f");

	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		UserMusic::SetLoopPoint(entry.slotName, loop);
		MusicRefresh::ReloadLibrary();
	}

	ImGui::TableNextColumn();
	UiText::Muted("%s", entry.note.c_str());
}

void MusicPanel::DrawMyMusicTable()
{
	UiText::Help("Loop from is the point, in seconds, where the track restarts when it ends. At 0 "
		"the whole track repeats, intro included. Set it past the intro to loop like UNI2's "
		"music; soundpacks save this as the track's loop point.");

	if (!ImGui::BeginTable("##usermusic", 5,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp |
		ImGuiTableFlags_ScrollY, ImVec2(0.0f, Ui::Scaled(190.0f))))
	{
		return;
	}

	ImGui::TableSetupColumn(Tr("Folder"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(90.0f));
	ImGui::TableSetupColumn(Tr("File"));
	ImGui::TableSetupColumn(Tr("State"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(70.0f));
	ImGui::TableSetupColumn(Tr("Loop from"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(80.0f));
	ImGui::TableSetupColumn(Tr("Notes"));
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();

	int row = 0;

	for (const UserMusic::Entry& entry : m_music)
	{
		ImGui::PushID(row++);
		DrawMyMusicRow(entry);
		ImGui::PopID();
	}

	ImGui::EndTable();
}

void MusicPanel::DrawGetOst()
{
	UiText::Muted("Take the soundtrack from another game you have");
	UiText::Help("Pick the folder with UNIclr.exe, UNIst.exe, MBTL.exe or MBAA.exe. The mod reads "
		"that game's music from your copy and installs it as a soundpack, with song titles and loop "
		"points. Nothing is downloaded, and running it again on the same game replaces what it "
		"added.");

	ImGui::BeginDisabled(OstImport::IsBusy());

	if (ImGui::Button(TrLabel("Get OST from French-Bread games")))
		m_ostDialog.BeginFolder("Pick the game folder to take the soundtrack from");

	ImGui::EndDisabled();

	std::string picked;

	if (m_ostDialog.TakeResult(picked))
	{
		const OstImport::Source source = OstImport::Detect(picked.c_str());

		if (OstImport::IsSupported(source))
			OstImport::Begin(picked.c_str());
		else
			UiText::Warn("That folder holds %s.", OstImport::SourceName(source));
	}

	if (OstImport::IsBusy())
	{
		ImGui::ProgressBar(OstImport::Progress() / 100.0f, ImVec2(Ui::Scaled(240.0f), 0.0f));
		UiText::Warn("%s", OstImport::StatusText());
		return;
	}

	if (OstImport::Progress() > 0)
		UiText::Muted("%s", OstImport::StatusText());
}

void MusicPanel::DrawTransfer()
{
	UiText::Muted("Share your soundpacks");
	UiText::Help("Export saves one zip with everything a friend needs: the audio, the slot table, "
		"the picker list, every soundpack and anything you put in the Music folder yourself. "
		"Import loads one back.");

	ImGui::BeginDisabled(SoundpackTransfer::IsBusy());

	if (ImGui::Button(TrLabel("Export soundpacks")))
	{
		m_exportDialog.BeginSave("Export soundpacks", "Zip archive\0*.zip\0\0",
			"UNI2-IM-Soundpacks.zip");
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Import soundpacks")))
		m_importDialog.BeginOpen("Import soundpacks", "Zip archive\0*.zip\0\0");

	ImGui::EndDisabled();

	std::string picked;

	if (m_exportDialog.TakeResult(picked))
		SoundpackTransfer::Export(picked.c_str());

	if (m_importDialog.TakeResult(picked))
		SoundpackTransfer::Import(picked.c_str());

	if (SoundpackTransfer::IsBusy())
		UiText::Warn("%s", SoundpackTransfer::StatusText());
	else
		UiText::Muted("%s", SoundpackTransfer::StatusText());
}

bool MusicPanel::PassesFilter(int id, const char* name) const
{
	return m_jukebox.Shows(id) && Matches(name, m_search);
}

void MusicPanel::DrawShuffle()
{
	bool shuffle = BgmCatalog::ShuffleEnabled();

	if (ImGui::Checkbox(TrLabel("Randomizer"), &shuffle))
	{
		BgmCatalog::SetShuffleEnabled(shuffle);

		if (shuffle)
			BgmControl::Reshuffle();
	}

	UiText::Help("Each screen that asks for music gets a random track from this list. It picks once "
		"per screen, so a new round or a training reset keeps the track; press Draw again to change "
		"it. Rules are ignored while this is on, and tracks you switch off are never picked.");

	ImGui::SameLine();

	ImGui::BeginDisabled(!shuffle);

	if (ImGui::SmallButton(TrLabel("Draw again")))
		BgmControl::Reshuffle();

	ImGui::EndDisabled();

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Enable all")))
		BgmCatalog::SetAllAllowed(true);

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Disable all")))
		BgmCatalog::SetAllAllowed(false);

	ImGui::SameLine();
	UiText::Muted("%d in the draw", BgmCatalog::AllowedCount());
}

void MusicPanel::DrawJukebox()
{
	DrawShuffle();

	Ui::SetItemWidth(kComboWidth);
	ImGui::InputTextWithHint("##search", Tr("Search by name"), m_search, IM_ARRAYSIZE(m_search));

	std::vector<int> filteredIds;
	int totalTracks = 0;
	CollectFilteredTracks(filteredIds, totalTracks);

	ImGui::SameLine();
	DrawTrackCount(filteredIds, totalTracks);
	DrawVolumeHelp();

	const float footer = ImGui::GetTextLineHeightWithSpacing() * kFooterLines + ImGui::GetStyle().ItemSpacing.y;
	const float height = std::max(Ui::Scaled(kTrackAreaLeast), ImGui::GetContentRegionAvail().y - footer);

	m_jukebox.DrawPlaylists(Ui::Scaled(kAlbumListWidth), height);
	ImGui::SameLine();
	ImGui::BeginGroup();
	DrawTrackTable(filteredIds, height);
	ImGui::EndGroup();

	UiText::Muted("Play starts a track and keeps it playing. Press Stop to give the game its music "
		"back.");
	UiText::Muted("Right-click a track or a playlist for more options. Double-click a track to play it.");
}

void MusicPanel::DrawVolumeHelp()
{
	UiText::Help("Volume is saved per track in bgm.ini and applies when you let go of the slider. "
		"It can only make a track quieter, never louder than it was recorded. To make one track "
		"louder, raise the game's BGM volume and turn the others down here.");

	if (BgmVolume::CustomCount() == 0)
		return;

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Reset volumes")))
	{
		BgmVolume::ResetAll();
		BgmControl::RefreshVolume();
	}

	ImGui::SameLine();
	UiText::Muted("%d track(s) turned down", BgmVolume::CustomCount());
}

void MusicPanel::CollectFilteredTracks(std::vector<int>& outIds, int& outTotal) const
{
	outIds.clear();
	outTotal = 0;

	for (int index = 0; index < BgmCatalog::Count(); ++index)
	{
		const int id = BgmCatalog::IdAt(index);

		if (!BgmCatalog::IsListed(id))
			continue;

		++outTotal;

		char name[224] = {};

		if (BgmNames::Describe(id, name, sizeof(name)) && PassesFilter(id, name))
			outIds.push_back(id);
	}
}

void MusicPanel::DrawTrackCount(const std::vector<int>& filteredIds, int total)
{
	const int shown = static_cast<int>(filteredIds.size());

	if (shown == total)
	{
		UiText::Muted("%d tracks", total);
		return;
	}

	UiText::Muted("%d of %d tracks", shown, total);
}

void MusicPanel::SetUpTrackColumns()
{
	ImGui::TableSetupColumn(Tr("On"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(30.0f));
	ImGui::TableSetupColumn(Tr("Source"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(56.0f));
	ImGui::TableSetupColumn(Tr("Track"));
	ImGui::TableSetupColumn(Tr("Where it plays"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(150.0f));
	ImGui::TableSetupColumn(Tr("Loop"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(70.0f));
	ImGui::TableSetupColumn(Tr("Volume"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(110.0f));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(56.0f));
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();
}

void MusicPanel::DrawTrackRow(int id, const char* name, bool playing)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();

	bool allowed = BgmCatalog::IsAllowed(id);

	if (ImGui::Checkbox("##on", &allowed))
		BgmCatalog::SetAllowed(id, allowed);

	ImGui::TableNextColumn();
	UiText::Muted("%s", BgmLibrary::SourceTag(id));

	ImGui::TableNextColumn();
	DrawTrackName(id, name, playing, allowed);

	ImGui::TableNextColumn();
	DrawWherePlays(id);

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(BgmLibrary::Loops(id) ? "yes" : "no");

	ImGui::TableNextColumn();
	DrawTrackVolume(id, -FLT_MIN);

	ImGui::TableNextColumn();

	if (ImGui::SmallButton(TrLabel("Play")))
		BgmControl::Play(id);
}

void MusicPanel::DrawTrackName(int id, const char* name, bool playing, bool allowed)
{
	if (playing)
		ImGui::PushStyleColor(ImGuiCol_Text, UiText::GoodColour());
	else if (!allowed)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

	const bool clicked = ImGui::Selectable(name, false, ImGuiSelectableFlags_AllowDoubleClick);

	if (playing || !allowed)
		ImGui::PopStyleColor();

	if (clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		BgmControl::Play(id);

	if (!ImGui::BeginPopupContextItem("##trackmenu"))
		return;

	DrawTrackMenu(id, name);
	ImGui::EndPopup();
}

void MusicPanel::DrawWherePlays(int id)
{
	const int scene = m_jukebox.PackSceneOf(id);

	if (scene < 0)
	{
		ImGui::TextUnformatted(BgmLibrary::IsLibraryId(id) ? "-" : BgmTable::DescribeSlot(id));
		return;
	}

	char text[224] = {};
	DescribeScene(scene, text, sizeof(text));
	ImGui::TextUnformatted(text);
}

void MusicPanel::DrawTrackMenu(int id, const char* name)
{
	ImGui::TextDisabled("%s", name);
	ImGui::Separator();

	if (ImGui::MenuItem(TrLabel("Play")))
		BgmControl::Play(id);

	const bool allowed = BgmCatalog::IsAllowed(id);

	if (ImGui::MenuItem(TrLabel("In the randomizer draw"), nullptr, allowed))
		BgmCatalog::SetAllowed(id, !allowed);

	ImGui::TextUnformatted(Tr("Volume"));
	ImGui::SameLine();
	DrawTrackVolume(id, Ui::Scaled(kMenuSliderWidth));
	DrawTrackLoop(id);

	ImGui::Separator();
	DrawTrackPackMenu(id);
	DrawTrackRulesMenu(id);
	DrawTrackDelete(id);
}

void MusicPanel::DrawTrackLoop(int id)
{
	const UserMusic::Entry* const mine = UserTrackOf(id);

	if (mine == nullptr)
	{
		ImGui::TextDisabled("%s", Tr(BgmLibrary::Loops(id) ? TrKey("Loops at the end: yes") : TrKey("Loops at the end: no")));
		return;
	}

	float loop = static_cast<float>(mine->loopPos);

	ImGui::TextUnformatted(Tr("Loop from (s)"));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(Ui::Scaled(kMenuSliderWidth));
	ImGui::InputFloat("##trackloop", &loop, 0.0f, 0.0f, "%.3f");

	if (!ImGui::IsItemDeactivatedAfterEdit())
		return;

	UserMusic::SetLoopPoint(mine->slotName, loop);
	MusicRefresh::ReloadLibrary();
}

void MusicPanel::DrawTrackDelete(int id)
{
	const UserMusic::Entry* const mine = UserTrackOf(id);

	if (mine == nullptr || !ImGui::MenuItem(TrLabel("Delete music file")))
		return;

	if (!MoveToRecycleBin(mine->sourcePath))
	{
		m_jukebox.Report(false, TrKey("The file could not be moved to the Recycle Bin."));
		return;
	}

	MusicRefresh::Rescan();
	m_jukebox.Report(true, TrKey("Moved to the Recycle Bin."));
}

void MusicPanel::DrawTrackPackMenu(int id)
{
	if (ImGui::BeginMenu(TrLabel("Soundpacks")))
	{
		for (int index = 0; index < BgmThemes::Count(); ++index)
		{
			const BgmThemes::Theme* const theme = BgmThemes::Get(index);
			const bool holds = SoundpackEdit::Holds(theme->id, id);

			ImGui::PushID(index);

			if (ImGui::MenuItem(theme->name, nullptr, holds))
				TogglePackTrack(theme->id, id, holds);

			ImGui::PopID();
		}

		if (BgmThemes::Count() > 0)
			ImGui::Separator();

		if (ImGui::MenuItem(TrLabel("New soundpack with this track...")))
			m_jukebox.AskNewSoundpack(id);

		ImGui::EndMenu();
	}

	const char* const pack = m_jukebox.SelectedPack();

	if (pack == nullptr || !SoundpackEdit::Holds(pack, id))
		return;

	DrawTrackSceneMenu(pack, id);

	if (ImGui::MenuItem(TrLabel("Remove from this soundpack")))
		SoundpackEdit::RemoveTrack(pack, id);
}

void MusicPanel::DrawTrackSceneMenu(const char* pack, int id)
{
	if (!ImGui::BeginMenu(TrLabel("Plays instead of")))
		return;

	const int current = m_jukebox.PackSceneOf(id);

	for (const int scene : SoundpackEdit::Scenes())
	{
		char label[224] = {};
		DescribeScene(scene, label, sizeof(label));

		ImGui::PushID(scene);

		if (ImGui::MenuItem(label, nullptr, scene == current))
			SoundpackEdit::SetScene(pack, id, scene);

		ImGui::PopID();
	}

	ImGui::EndMenu();
}

void MusicPanel::TogglePackTrack(const char* pack, int id, bool holds)
{
	if (holds)
	{
		SoundpackEdit::RemoveTrack(pack, id);
		return;
	}

	std::string error;

	if (!SoundpackEdit::AddTrack(pack, id, error))
		m_jukebox.Report(false, error);
}

void MusicPanel::DrawTrackRulesMenu(int id)
{
	if (!ImGui::BeginMenu(TrLabel("Rules")))
		return;

	int removed = -1;

	for (int index = 0; index < BgmRules::Count(); ++index)
	{
		const BgmRules::Rule* const rule = BgmRules::Get(index);

		if (rule == nullptr || rule->bgm != id || rule->fromTheme)
			continue;

		char text[448] = {};
		DescribeRule(*rule, text, sizeof(text));

		ImGui::PushID(index);

		if (ImGui::MenuItem(TrFormat("Remove: %s", text).c_str()))
			removed = index;

		ImGui::PopID();
	}

	ImGui::Separator();

	if (ImGui::MenuItem(TrLabel("New rule with this track...")))
	{
		m_draft.bgm = id;
		m_openRulePopup = true;
	}

	ImGui::EndMenu();

	if (removed < 0)
		return;

	BgmRules::Remove(removed);
	BgmRules::Save();
}

void MusicPanel::DrawRulePopup()
{
	if (m_openRulePopup)
	{
		ImGui::OpenPopup(kRulePopup);
		m_openRulePopup = false;
	}

	if (!ImGui::BeginPopup(kRulePopup))
		return;

	DrawRuleEditor();

	if (ImGui::Button(TrLabel("Close")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

const UserMusic::Entry* MusicPanel::UserTrackOf(int id)
{
	const BgmLibrary::Track* const track = BgmLibrary::Get(id);

	if (track == nullptr)
		return nullptr;

	RefreshMusicList();

	for (const UserMusic::Entry& entry : m_music)
	{
		if (_stricmp(entry.slotName.c_str(), track->file) == 0)
			return &entry;
	}

	return nullptr;
}

void MusicPanel::DrawTrackVolume(int id, float width)
{
	int percent = BgmVolume::Get(id);

	ImGui::SetNextItemWidth(width);

	if (ImGui::SliderInt("##volume", &percent, 0, BgmVolume::kFullPercent, "%d%%"))
	{
		BgmVolume::Set(id, percent);
		BgmControl::RefreshVolume();
	}

	if (ImGui::IsItemDeactivatedAfterEdit())
		BgmVolume::Save();
}

void MusicPanel::DrawTrackTable(const std::vector<int>& filteredIds, float height)
{
	if (!ImGui::BeginTable("##bgmtracks", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
		ImVec2(0.0f, height)))
	{
		return;
	}

	SetUpTrackColumns();

	const int playing = BgmControl::Current();

	for (size_t index = 0; index < filteredIds.size(); ++index)
	{
		const int id = filteredIds[index];

		char name[224] = {};

		if (!BgmNames::Describe(id, name, sizeof(name)))
			continue;

		ImGui::PushID(static_cast<int>(index));
		DrawTrackRow(id, name, id == playing);
		ImGui::PopID();
	}

	ImGui::EndTable();
}

void MusicPanel::DrawRules()
{
	bool enabled = BgmRules::IsEnabled();

	if (ImGui::Checkbox(TrLabel("Apply my music rules"), &enabled))
	{
		BgmRules::SetEnabled(enabled);
		BgmRules::Save();
	}

	UiText::Help("A rule swaps one track for another. Matchup and Character rules only work in "
		"battle, and a Replace rule works on any screen. With this off the game plays its normal "
		"music, and the randomizer in Browse overrides rules while it is on.");

	DrawRuleTransfer();

	const int count = BgmRules::Count();

	if (count == 0)
	{
		UiText::Muted("No rules yet. The game has only three matchup themes; rules let you add as "
			"many as you want.");
		return;
	}

	const int removeIndex = DrawRuleTable(count);

	if (removeIndex < 0)
		return;

	BgmRules::Remove(removeIndex);
	BgmRules::Save();
}

void MusicPanel::DrawRuleTransfer()
{
	ImGui::BeginDisabled(BgmRules::Count() == 0);

	if (ImGui::SmallButton(TrLabel("Export rules")))
		m_rulesExportDialog.BeginSave("Export rules", "Rule list\0*.txt\0\0", "bgm-rules.txt");

	ImGui::EndDisabled();

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Import rules")))
		m_rulesImportDialog.BeginOpen("Import rules", "Rule list\0*.txt\0\0");

	ImGui::SameLine();
	UiText::Help("Export saves your rules to a text file you can share. Import adds the rules from "
		"a file to the ones you already have, without removing any.");

	std::string rulesPath;

	if (m_rulesExportDialog.TakeResult(rulesPath))
		BgmRules::ExportTo(rulesPath.c_str());

	if (m_rulesImportDialog.TakeResult(rulesPath))
		BgmRules::ImportFrom(rulesPath.c_str());
}

bool MusicPanel::DrawRuleRow(int index, const BgmRules::Rule& stored)
{
	BgmRules::Rule rule = stored;

	ImGui::TableNextRow();
	ImGui::TableNextColumn();

	if (ImGui::Checkbox("##on", &rule.enabled))
	{
		BgmRules::Update(index, rule);
		BgmRules::Save();
	}

	ImGui::TableNextColumn();

	if (rule.fromTheme)
		UiText::Muted("Theme");
	else
		ImGui::TextUnformatted(BgmRules::KindName(rule.kind));

	ImGui::TableNextColumn();
	char text[512] = {};
	DescribeRule(rule, text, sizeof(text));
	ImGui::TextUnformatted(text);

	ImGui::TableNextColumn();

	ImGui::BeginDisabled(!BgmLibrary::IsPlayable(rule.bgm));

	if (ImGui::SmallButton(TrLabel("Preview")))
		BgmControl::Play(rule.bgm);

	ImGui::EndDisabled();
	ImGui::SameLine();
	return ImGui::SmallButton(TrLabel("Remove"));
}

int MusicPanel::DrawRuleTable(int count)
{
	if (!ImGui::BeginTable("##bgmrules", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp |
		ImGuiTableFlags_ScrollY, ImVec2(0.0f, Ui::Scaled(180.0f))))
	{
		return -1;
	}

	ImGui::TableSetupColumn(Tr("On"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(34.0f));
	ImGui::TableSetupColumn(Tr("Kind"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(90.0f));
	ImGui::TableSetupColumn(Tr("Rule"));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(110.0f));
	ImGui::TableHeadersRow();

	int removeIndex = -1;

	for (int i = 0; i < count; ++i)
	{
		const BgmRules::Rule* stored = BgmRules::Get(i);

		if (stored == nullptr)
			continue;

		ImGui::PushID(i);

		if (DrawRuleRow(i, *stored))
			removeIndex = i;

		ImGui::PopID();
	}

	ImGui::EndTable();
	return removeIndex;
}

void MusicPanel::DrawRuleEditor()
{
	ImGui::TextUnformatted(Tr("Add a rule"));

	const char* const kinds[] = { Tr("Matchup"), Tr("Character"), Tr("Any scene or track") };

	Ui::SetItemWidth(kComboWidth);
	ImGui::Combo(TrLabel("When"), &m_draft.kind, kinds, IM_ARRAYSIZE(kinds));

	if (m_draft.kind == BgmRules::Kind_Matchup)
	{
		DrawCharacterCombo("Left", m_draft.a);
		DrawCharacterCombo("Right", m_draft.b);
		ImGui::Checkbox(TrLabel("Either side of the screen"), &m_draft.bothWays);
	}
	else if (m_draft.kind == BgmRules::Kind_Character)
	{
		DrawCharacterCombo("Character", m_draft.a);
	}
	else
	{
		UiText::Help("This list has every screen with music: character select, the main menu, the "
			"network menu, the VS screen, win demo, continue, game over, the story tracks and every "
			"battle theme.");
		DrawTrackCombo("Replace", m_draft.a, true);
	}

	DrawTrackCombo("Play", m_draft.bgm);

	const bool valid = BgmLibrary::IsPlayable(m_draft.bgm);

	if (!valid)
		UiText::Warn("That pick has no track.");

	ImGui::BeginDisabled(!valid);

	if (ImGui::Button(TrLabel("Add rule")))
	{
		m_draft.enabled = true;
		m_draft.fromTheme = false;

		if (BgmRules::Add(m_draft))
			BgmRules::Save();
	}

	ImGui::EndDisabled();
}

bool MusicPanel::DrawCharacterCombo(const char* label, int& chara)
{
	const int count = CharaTables::GetCharaCount();

	if (chara < 0 || chara >= count)
		chara = 0;

	Ui::SetItemWidth(kComboWidth);

	bool changed = false;

	if (ImGui::BeginCombo(TrLabel(label), CharacterName(chara)))
	{
		for (int i = 0; i < count; ++i)
		{
			const bool selected = i == chara;

			if (ImGui::Selectable(CharacterName(i), selected))
			{
				chara = i;
				changed = true;
			}

			ComboNav::KeepSelectedInView(selected);
		}

		ImGui::EndCombo();
	}

	const int steps = ComboNav::WheelSteps();
	const int target = chara + steps;

	if (steps != 0 && target >= 0 && target < count)
	{
		chara = target;
		changed = true;
	}

	return changed;
}

bool MusicPanel::DrawSceneCombo(int& scene)
{
	char current[224] = {};
	DescribeScene(scene, current, sizeof(current));

	ImGui::SetNextItemWidth(-1.0f);

	bool changed = false;

	if (!ImGui::BeginCombo("##scene", current))
		return false;

	for (int id = 0; id < BgmTable::SlotCount(); ++id)
	{
		if (!IsScene(id))
			continue;

		char text[224] = {};
		DescribeScene(id, text, sizeof(text));

		const bool selected = id == scene;

		ImGui::PushID(id);

		if (ImGui::Selectable(text, selected))
		{
			scene = id;
			changed = true;
		}

		ComboNav::KeepSelectedInView(selected);

		ImGui::PopID();
	}

	ImGui::EndCombo();
	return changed;
}

bool MusicPanel::DrawTrackComboList(bool sceneOnly, int& bgm)
{
	if (ImGui::IsWindowAppearing())
	{
		m_pick[0] = 0;
		ImGui::SetKeyboardFocusHere();
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##pick", Tr("Search"), m_pick, IM_ARRAYSIZE(m_pick));

	ImGui::Separator();

	const int total = sceneOnly ? BgmTable::SlotCount() : BgmCatalog::Count();

	bool changed = false;

	for (int index = 0; index < total; ++index)
	{
		const int id = BgmCatalog::IdAt(index);

		if (!IsSelectable(id, sceneOnly))
			continue;

		char text[224] = {};
		DescribeEntry(id, sceneOnly, text, sizeof(text));

		if (!Matches(text, m_pick))
			continue;

		const bool selected = id == bgm;

		ImGui::PushID(index);

		if (ImGui::Selectable(text, selected))
		{
			bgm = id;
			changed = true;
		}

		ComboNav::KeepSelectedInView(selected);

		ImGui::PopID();
	}

	return changed;
}

bool MusicPanel::DrawTrackCombo(const char* label, int& bgm, bool sceneOnly)
{
	if (!IsSelectable(bgm, sceneOnly))
		bgm = 1;

	char current[224] = {};
	DescribeEntry(bgm, sceneOnly, current, sizeof(current));

	Ui::SetItemWidth(kComboWidth * 1.6f);

	bool changed = false;

	if (ImGui::BeginCombo(TrLabel(label), current))
	{
		changed = DrawTrackComboList(sceneOnly, bgm);
		ImGui::EndCombo();
	}

	const int steps = ComboNav::WheelSteps();

	if (steps == 0)
		return changed;

	const int next = StepListed(bgm, steps, sceneOnly);

	if (next == bgm)
		return changed;

	bgm = next;
	return true;
}
