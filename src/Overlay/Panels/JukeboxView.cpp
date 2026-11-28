#include "Overlay/Panels/JukeboxView.h"

#include "Core/FileSystem.h"
#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Game/Audio/BgmCatalog.h"
#include "Game/Audio/BgmLibrary.h"
#include "Game/Audio/MusicRefresh.h"
#include "Game/Audio/OstCovers.h"
#include "Game/Audio/SoundpackEdit.h"
#include "Game/Audio/SoundpackTransfer.h"
#include "Game/Audio/UserMusic.h"
#include "Overlay/Framework/DropRouter.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <Windows.h>

#include <cctype>
#include <map>

namespace {

constexpr const char* kCoverDrop = "music-covers";
constexpr int kCoverDropPriority = 25;
constexpr float kRowCoverWidth = 112.0f;
constexpr float kRowCoverHeight = 63.0f;
constexpr float kNameWidth = 220.0f;
constexpr char kAllTracksMark[] = "ALL";
constexpr char kNewPackPopup[] = "##newpack";
constexpr char kDeletePackPopup[] = "##deletepack";
constexpr char kZipFilter[] = "Zip archive\0*.zip\0\0";
constexpr char kDefaultMusicFolder[] = "My Music";
constexpr int kStatusBytes = 224;

std::string ZipNameFor(const char* name)
{
	return SoundpackPack::FolderName(name) + ".zip";
}

bool HasLetters(const char* text)
{
	for (const char* cursor = text; *cursor != '\0'; ++cursor)
	{
		if (isalnum(static_cast<unsigned char>(*cursor)) != 0)
			return true;
	}

	return false;
}

bool IsUserFolder(const std::string& tag)
{
	const DWORD attributes = GetFileAttributesA(UserMusic::PackFolder(tag).c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool HasAlbum(const std::vector<MusicAlbums::Album>& albums, const char* id)
{
	for (const MusicAlbums::Album& album : albums)
	{
		if (_stricmp(album.tag.c_str(), id) == 0)
			return true;
	}

	return false;
}

ImVec2 RowCover()
{
	return Ui::Scaled(kRowCoverWidth, kRowCoverHeight);
}

}

void JukeboxView::BeginFrame()
{
	EnsureDropConsumer();
	DropRouter::SetActive(kCoverDrop, true);
	m_art.BeginFrame();
	m_picker.Update();
	TakeDialogs();

	if (m_ostCovers.TakeFinished())
		m_art.ForgetAll();
}

void JukeboxView::OnClosed()
{
	DropRouter::SetActive(kCoverDrop, false);
	m_art.Release();
	m_fetchChecked = false;
}

void JukeboxView::DrawTrackCover(int id, const ImVec2& box)
{
	if (id < 0)
	{
		m_art.DrawPlaceholder("-", box);
		return;
	}

	m_art.Draw(CoverPaths::Kind::Tag, BgmLibrary::SourceTag(id), box);
}

void JukeboxView::DrawPlaylists(float width, float height)
{
	int total = 0;
	const std::vector<MusicAlbums::Album> albums = CollectAlbums(total);

	if (!m_fetchChecked)
	{
		FetchMissingCovers(albums);
		m_fetchChecked = true;
	}

	if (ImGui::BeginChild("##playlists", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		DrawAllTracksRow(total);
		DrawAlbums(albums);
		ImGui::SeparatorText(Tr("Soundpacks"));
		DrawPacks(albums);

		if (ImGui::BeginPopupContextWindow("##listmenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
		{
			DrawAddMusicItem(kDefaultMusicFolder, std::string());
			ImGui::Separator();
			DrawListMenuItems();
			ImGui::EndPopup();
		}
	}

	ImGui::EndChild();
}

void JukeboxView::DrawSoundpackCover(const BgmThemes::Theme& theme, float side)
{
	ImGui::PushID(theme.id);
	m_art.Draw(CoverPaths::Kind::Soundpack, theme.id, ImVec2(side, side));

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", Tr("Right-click to change the cover."));

	if (ImGui::BeginPopupContextItem("##packcover"))
	{
		DrawCoverItems(CoverPaths::Kind::Soundpack, theme.id);
		ImGui::EndPopup();
	}

	ImGui::PopID();
}

void JukeboxView::DrawPopups()
{
	DrawNewPackPopup();
	DrawDeletePackPopup();
	m_picker.DrawStatus();

	if (!m_transferStarted)
		return;

	if (SoundpackTransfer::IsBusy())
		UiText::Warn("%s", SoundpackTransfer::StatusText());
	else
		UiText::Muted("%s", SoundpackTransfer::StatusText());
}

bool JukeboxView::Shows(int id) const
{
	switch (m_pick)
	{
	case Pick::Album:
		return m_selected == BgmLibrary::SourceTag(id) || SoundpackEdit::Holds(m_selected.c_str(), id);
	case Pick::Pack:
		return SoundpackEdit::Holds(m_selected.c_str(), id);
	default:
		return true;
	}
}

const char* JukeboxView::SelectedPack() const
{
	if (m_pick == Pick::All || BgmThemes::IndexOf(m_selected.c_str()) < 0)
		return nullptr;

	return m_selected.c_str();
}

int JukeboxView::PackSceneOf(int id) const
{
	const char* const pack = SelectedPack();
	const int index = pack != nullptr ? BgmThemes::IndexOf(pack) : -1;

	for (int entry = 0; entry < BgmThemes::EntryCount(index); ++entry)
	{
		int scene = -1;
		int track = -1;

		if (BgmThemes::EntryAt(index, entry, scene, track) && track == id)
			return scene;
	}

	return -1;
}

void JukeboxView::AskNewSoundpack(int firstTrack)
{
	m_newPackName[0] = '\0';
	m_newPackTrack = firstTrack;
	m_openNewPack = true;
}

void JukeboxView::Report(bool good, const std::string& text)
{
	m_picker.SetStatus(good, text);
}

void JukeboxView::EnsureDropConsumer()
{
	if (m_dropRegistered)
		return;

	m_dropRegistered = true;
	DropRouter::Register({ kCoverDrop, { "png", "jpg", "jpeg", "bmp" }, false, kCoverDropPriority },
		[this](const std::vector<std::string>& paths) { CoversDropped(paths); });
}

void JukeboxView::CoversDropped(const std::vector<std::string>& paths)
{
	if (paths.empty())
		return;

	if (m_pick == Pick::All)
	{
		Report(false, TrKey("Pick an album or soundpack on the left, then drop the image on the window."));
		return;
	}

	const CoverPaths::Kind kind = m_pick == Pick::Pack ? CoverPaths::Kind::Soundpack : CoverPaths::Kind::Tag;
	m_picker.SetCover(kind, m_selected, paths.front());
}

std::vector<MusicAlbums::Album> JukeboxView::CollectAlbums(int& outTotal) const
{
	std::map<std::string, int> counts;
	outTotal = 0;

	for (int index = 0; index < BgmCatalog::Count(); ++index)
	{
		const int id = BgmCatalog::IdAt(index);

		if (!BgmCatalog::IsListed(id))
			continue;

		++counts[BgmLibrary::SourceTag(id)];
		++outTotal;
	}

	std::vector<MusicAlbums::Album> albums;
	albums.reserve(counts.size());

	for (const auto& count : counts)
		albums.push_back({ count.first, count.second });

	return MusicAlbums::Ordered(albums);
}

void JukeboxView::FetchMissingCovers(const std::vector<MusicAlbums::Album>& albums)
{
	std::vector<std::string> missing;

	for (const MusicAlbums::Album& album : albums)
	{
		if (!m_art.Has(CoverPaths::Kind::Tag, album.tag))
			missing.push_back(album.tag);
	}

	m_ostCovers.Start(missing);
}

bool JukeboxView::DrawRow(CoverPaths::Kind kind, const std::string& name, const std::string& label,
	const std::string& detail, bool selected)
{
	const ImVec2 cover = RowCover();
	const bool clicked = ListRow::Begin(selected, cover.y);

	m_art.Draw(kind, name.empty() ? std::string(BgmLibrary::kVanillaTag) : name, cover);

	ImGui::SameLine();
	ListRow::Texts(label.c_str(), detail.c_str(), Ui::Scaled(kNameWidth));
	return clicked;
}

void JukeboxView::DrawAllTracksRow(int total)
{
	ImGui::PushID(kAllTracksMark);

	if (DrawRow(CoverPaths::Kind::Tag, "", Tr("All tracks"), TrFormat("%d tracks", total), m_pick == Pick::All))
		m_pick = Pick::All;

	if (ImGui::BeginPopup(ListRow::kMenu))
	{
		DrawAddMusicItem(kDefaultMusicFolder, std::string());
		ImGui::Separator();
		DrawListMenuItems();
		ImGui::EndPopup();
	}

	ImGui::PopID();
}

void JukeboxView::DrawAlbums(const std::vector<MusicAlbums::Album>& albums)
{
	bool albumFound = false;

	ImGui::PushID("albums");

	for (const MusicAlbums::Album& album : albums)
	{
		const bool selected = m_pick == Pick::Album && m_selected == album.tag;
		albumFound = albumFound || selected;

		ImGui::PushID(album.tag.c_str());

		if (DrawRow(CoverPaths::Kind::Tag, album.tag, MusicAlbums::Label(album.tag), AlbumDetail(album), selected))
		{
			m_pick = Pick::Album;
			m_selected = album.tag;
			albumFound = true;
		}

		if (ImGui::BeginPopup(ListRow::kMenu))
		{
			DrawAlbumMenu(album.tag);
			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	ImGui::PopID();

	if (m_pick == Pick::Album && !albumFound)
		m_pick = Pick::All;
}

void JukeboxView::DrawPacks(const std::vector<MusicAlbums::Album>& albums)
{
	const int active = BgmThemes::ActiveIndex();
	bool packFound = false;
	int shown = 0;

	ImGui::PushID("packs");

	for (int index = 0; index < BgmThemes::Count(); ++index)
	{
		const BgmThemes::Theme* const theme = BgmThemes::Get(index);

		if (HasAlbum(albums, theme->id))
			continue;

		const bool selected = m_pick == Pick::Pack && _stricmp(m_selected.c_str(), theme->id) == 0;
		packFound = packFound || selected;
		++shown;

		const std::string detail = index == active ? TrFormat("%d tracks, in use", theme->entryCount)
			: TrFormat("%d tracks", theme->entryCount);

		ImGui::PushID(theme->id);

		if (DrawRow(CoverPaths::Kind::Soundpack, theme->id, theme->name, detail, selected))
		{
			m_pick = Pick::Pack;
			m_selected = theme->id;
			packFound = true;
		}

		if (ImGui::BeginPopup(ListRow::kMenu))
		{
			DrawPackMenu(*theme);
			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	ImGui::PopID();

	if (shown == 0)
		UiText::Muted("%s", TrKey("No soundpacks yet. Right-click here to make one."));

	if (m_pick == Pick::Pack && !packFound)
		m_pick = HasAlbum(albums, m_selected.c_str()) ? Pick::Album : Pick::All;
}

std::string JukeboxView::AlbumDetail(const MusicAlbums::Album& album) const
{
	const int pack = BgmThemes::IndexOf(album.tag.c_str());

	if (pack < 0)
		return TrFormat("%d tracks", album.tracks);

	if (pack == BgmThemes::ActiveIndex())
		return TrFormat("%d tracks, soundpack in use", album.tracks);

	return TrFormat("%d tracks, soundpack", album.tracks);
}

void JukeboxView::DrawListMenuItems()
{
	const bool busy = SoundpackTransfer::IsBusy();

	if (ImGui::MenuItem(TrLabel("New soundpack...")))
		AskNewSoundpack(-1);

	if (ImGui::MenuItem(TrLabel("Import soundpack..."), nullptr, false, !busy))
		m_importDialog.BeginOpen(Tr("Import soundpack"), kZipFilter);

	if (ImGui::MenuItem(TrLabel("Export everything..."), nullptr, false, !busy))
		m_exportAllDialog.BeginSave(Tr("Export everything"), kZipFilter, "UNI2-IM-Soundpacks.zip");
}

void JukeboxView::DrawAlbumMenu(const std::string& tag)
{
	DrawAddMusicItem(IsUserFolder(tag) ? tag : std::string(kDefaultMusicFolder), std::string());
	ImGui::Separator();
	DrawCoverItems(CoverPaths::Kind::Tag, tag);

	const BgmThemes::Theme* const pack = BgmThemes::Get(BgmThemes::IndexOf(tag.c_str()));

	if (pack != nullptr)
	{
		ImGui::Separator();
		DrawPackItems(*pack);
	}

	if (IsUserFolder(tag))
	{
		ImGui::Separator();

		if (ImGui::MenuItem(TrLabel("Delete this music folder")))
			DeleteMusicFolder(tag);
	}

	ImGui::Separator();
	DrawListMenuItems();
}

void JukeboxView::DrawPackItems(const BgmThemes::Theme& theme)
{
	const bool active = BgmThemes::IndexOf(theme.id) == BgmThemes::ActiveIndex();

	if (active && ImGui::MenuItem(TrLabel("Back to vanilla")))
		BgmThemes::Clear();

	if (!active && ImGui::MenuItem(TrLabel("Apply"), nullptr, false, theme.readyCount > 0))
		BgmThemes::Apply(BgmThemes::IndexOf(theme.id));

	if (ImGui::MenuItem(TrLabel("Export this soundpack..."), nullptr, false, !SoundpackTransfer::IsBusy()))
	{
		m_exportPack = theme.id;
		m_exportPackDialog.BeginSave(Tr("Export this soundpack"), kZipFilter, ZipNameFor(theme.name).c_str());
	}

	if (ImGui::MenuItem(TrLabel("Delete soundpack")))
	{
		m_deletePack = theme.id;
		m_openDeletePack = true;
	}
}

void JukeboxView::DrawPackMenu(const BgmThemes::Theme& theme)
{
	DrawAddMusicItem(kDefaultMusicFolder, theme.id);
	ImGui::Separator();
	DrawPackItems(theme);
	ImGui::Separator();
	DrawCoverItems(CoverPaths::Kind::Soundpack, theme.id);
	ImGui::Separator();
	DrawListMenuItems();
}

void JukeboxView::DrawAddMusicItem(const std::string& folder, const std::string& pack)
{
	if (!ImGui::MenuItem(TrLabel("Add music...")) || m_addMusicDialog.IsRunning())
		return;

	m_addFolder = folder;
	m_addPack = pack;
	m_addMusicDialog.BeginOpen(Tr("Pick the music to add"), UserMusic::SupportedFilter());
}

void JukeboxView::AddPickedMusic(const std::string& file)
{
	char status[kStatusBytes] = {};

	if (!UserMusic::Import(file, m_addFolder, status, sizeof(status)))
	{
		Report(false, status);
		return;
	}

	MusicRefresh::Rescan();

	if (m_addPack.empty())
	{
		Report(true, TrKey("Track added. It plays once it is ready."));
		return;
	}

	std::string error;
	const std::string slot = SlotOfImported(file);

	if (slot.empty() || !SoundpackEdit::AddRef(m_addPack.c_str(), slot, error))
	{
		Report(false, error.empty() ? std::string(TrKey("The track was added, but not to the soundpack.")) : error);
		return;
	}

	Report(true, TrKey("Track added to the soundpack. It plays once it is ready."));
}

std::string JukeboxView::SlotOfImported(const std::string& file) const
{
	const size_t slash = file.find_last_of("\\/");
	const std::string fileName = slash == std::string::npos ? file : file.substr(slash + 1);

	for (const UserMusic::Entry& entry : UserMusic::Snapshot())
	{
		if (_stricmp(entry.fileName.c_str(), fileName.c_str()) == 0 && _stricmp(entry.pack.c_str(), m_addFolder.c_str()) == 0)
			return entry.slotName;
	}

	return std::string();
}

void JukeboxView::DrawCoverItems(CoverPaths::Kind kind, const std::string& name)
{
	if (!m_picker.DrawMenuItems(kind, name))
		return;

	if (kind != CoverPaths::Kind::Tag || OstCovers::Find(name) == nullptr)
		return;

	m_ostCovers.Retry(name);
	m_fetchChecked = false;
}

void JukeboxView::DeleteMusicFolder(const std::string& tag)
{
	if (!MoveToRecycleBin(UserMusic::PackFolder(tag)))
	{
		Report(false, TrKey("The folder could not be moved to the Recycle Bin."));
		return;
	}

	m_pick = Pick::All;
	MusicRefresh::Rescan();
	Report(true, TrKey("Moved to the Recycle Bin."));
}

void JukeboxView::DrawNewPackPopup()
{
	if (m_openNewPack)
	{
		ImGui::OpenPopup(kNewPackPopup);
		m_openNewPack = false;
	}

	if (!ImGui::BeginPopup(kNewPackPopup))
		return;

	ImGui::TextUnformatted(Tr("Soundpack name"));
	Ui::SetItemWidth(240.0f);

	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();

	const bool entered = ImGui::InputText("##packname", m_newPackName, sizeof(m_newPackName),
		ImGuiInputTextFlags_EnterReturnsTrue);
	const bool named = HasLetters(m_newPackName);

	ImGui::BeginDisabled(!named);

	if (ImGui::Button(TrLabel("Create")) || (entered && named))
	{
		std::string error;

		if (SoundpackEdit::Create(m_newPackName, m_newPackTrack, error))
			Report(true, TrKey("Soundpack created. Right-click a track to add it."));
		else
			Report(false, error);

		ImGui::CloseCurrentPopup();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void JukeboxView::DrawDeletePackPopup()
{
	if (m_openDeletePack)
	{
		ImGui::OpenPopup(kDeletePackPopup);
		m_openDeletePack = false;
	}

	if (!ImGui::BeginPopup(kDeletePackPopup))
		return;

	const BgmThemes::Theme* const theme = BgmThemes::Get(BgmThemes::IndexOf(m_deletePack.c_str()));

	if (theme == nullptr)
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	ImGui::Text(Tr("Delete the soundpack %s? It goes to the Recycle Bin. The music files stay."), theme->name);

	if (ImGui::Button(TrLabel("Delete")))
	{
		std::string error;

		if (SoundpackEdit::Delete(m_deletePack.c_str(), error))
			Report(true, TrKey("Soundpack deleted."));
		else
			Report(false, error);

		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void JukeboxView::TakeDialogs()
{
	std::string picked;

	if (m_importDialog.TakeResult(picked) && !picked.empty())
		m_transferStarted = SoundpackTransfer::Import(picked.c_str()) || m_transferStarted;

	if (m_exportAllDialog.TakeResult(picked) && !picked.empty())
		m_transferStarted = SoundpackTransfer::Export(picked.c_str()) || m_transferStarted;

	if (m_addMusicDialog.TakeResult(picked) && !picked.empty())
		AddPickedMusic(picked);

	if (m_exportPackDialog.TakeResult(picked) && !picked.empty())
		m_transferStarted = SoundpackTransfer::ExportPack(m_exportPack.c_str(), picked.c_str()) || m_transferStarted;
}
