#pragma once

#include "Core/AsyncFileDialog.h"
#include "Game/Audio/BgmThemes.h"
#include "Game/Audio/MusicAlbums.h"
#include "Game/Audio/OstCoverFetch.h"
#include "Overlay/Panels/CoverPicker.h"
#include "Overlay/Widgets/CoverArt.h"

#include <imgui.h>

#include <string>
#include <vector>

class JukeboxView
{
public:
	void BeginFrame();
	void OnClosed();

	void DrawTrackCover(int id, const ImVec2& box);
	void DrawPlaylists(float width, float height);
	void DrawSoundpackCover(const BgmThemes::Theme& theme, float side);
	void DrawPopups();

	bool Shows(int id) const;
	const char* SelectedPack() const;
	int PackSceneOf(int id) const;

	void AskNewSoundpack(int firstTrack);
	void Report(bool good, const std::string& text);

private:
	enum class Pick
	{
		All,
		Album,
		Pack,
	};

	void EnsureDropConsumer();
	void CoversDropped(const std::vector<std::string>& paths);
	std::vector<MusicAlbums::Album> CollectAlbums(int& outTotal) const;
	void FetchMissingCovers(const std::vector<MusicAlbums::Album>& albums);

	bool DrawRow(CoverPaths::Kind kind, const std::string& name, const std::string& label, const std::string& detail,
		bool selected);
	void DrawAllTracksRow(int total);
	void DrawAlbums(const std::vector<MusicAlbums::Album>& albums);
	void DrawPacks(const std::vector<MusicAlbums::Album>& albums);
	std::string AlbumDetail(const MusicAlbums::Album& album) const;
	void DrawListMenuItems();
	void DrawAlbumMenu(const std::string& tag);
	void DrawPackItems(const BgmThemes::Theme& theme);
	void DrawPackMenu(const BgmThemes::Theme& theme);
	void DrawCoverItems(CoverPaths::Kind kind, const std::string& name);
	void DrawAddMusicItem(const std::string& folder, const std::string& pack);
	void AddPickedMusic(const std::string& file);
	std::string SlotOfImported(const std::string& file) const;
	void DeleteMusicFolder(const std::string& tag);
	void DrawNewPackPopup();
	void DrawDeletePackPopup();
	void TakeDialogs();

	CoverArt m_art;
	CoverPicker m_picker{ m_art };
	OstCoverFetch m_ostCovers;
	AsyncFileDialog m_importDialog;
	AsyncFileDialog m_exportAllDialog;
	AsyncFileDialog m_exportPackDialog;
	AsyncFileDialog m_addMusicDialog;
	Pick m_pick = Pick::All;
	std::string m_selected;
	std::string m_exportPack;
	std::string m_deletePack;
	std::string m_addFolder;
	std::string m_addPack;
	char m_newPackName[64] = {};
	int m_newPackTrack = -1;
	bool m_openNewPack = false;
	bool m_openDeletePack = false;
	bool m_dropRegistered = false;
	bool m_fetchChecked = false;
	bool m_transferStarted = false;
};
