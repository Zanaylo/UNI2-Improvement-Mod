#pragma once

#include "Core/AsyncFileDialog.h"
#include "Game/Audio/BgmRules.h"
#include "Game/Audio/BgmThemes.h"
#include "Game/Audio/UserMusic.h"
#include "Overlay/Panels/JukeboxView.h"

#include <vector>

class MusicPanel
{
public:
	void Draw();
	void OnClosed();

private:
	void EnsureDropConsumer();
	void ImportDropped(const std::vector<std::string>& paths);
	void DrawStatus();
	void DrawNowPlaying(int playing);
	void DrawSoundpacks();
	bool DrawSoundpackRow(const BgmThemes::Theme& theme, bool isActive);
	int DrawSoundpackTable(int count, int active);
	void DrawSoundpackControls(int active);
	void DrawMyMusic();
	void RefreshMusicList();
	void DrawMyMusicRow(const UserMusic::Entry& entry);
	void DrawMyMusicTable();
	void DrawGetOst();
	void DrawTransfer();
	void DrawShuffle();
	void DrawJukebox();
	void DrawVolumeHelp();
	void CollectFilteredTracks(std::vector<int>& outIds, int& outTotal) const;
	void DrawTrackCount(const std::vector<int>& filteredIds, int total);
	void SetUpTrackColumns();
	void DrawTrackRow(int id, const char* name, bool playing);
	void DrawTrackName(int id, const char* name, bool playing, bool allowed);
	void DrawWherePlays(int id);
	void DrawTrackMenu(int id, const char* name);
	void DrawTrackLoop(int id);
	void DrawTrackDelete(int id);
	void DrawTrackPackMenu(int id);
	void DrawTrackSceneMenu(const char* pack, int id);
	void TogglePackTrack(const char* pack, int id, bool holds);
	void DrawTrackRulesMenu(int id);
	void DrawRulePopup();
	const UserMusic::Entry* UserTrackOf(int id);
	void DrawTrackVolume(int id, float width);
	void DrawTrackTable(const std::vector<int>& filteredIds, float height);
	void DrawRules();
	void DrawRuleTransfer();
	bool DrawRuleRow(int index, const BgmRules::Rule& stored);
	int DrawRuleTable(int count);
	void DrawRuleEditor();

	bool PassesFilter(int id, const char* name) const;

	bool DrawTrackCombo(const char* label, int& bgm, bool sceneOnly = false);
	bool DrawTrackComboList(bool sceneOnly, int& bgm);
	bool DrawCharacterCombo(const char* label, int& chara);
	bool DrawSceneCombo(int& scene);

	BgmRules::Rule m_draft = { BgmRules::Kind_Matchup, 0, 1, 91, true, true };
	char m_search[64] = {};
	char m_pick[64] = {};
	AsyncFileDialog m_exportDialog;
	AsyncFileDialog m_importDialog;
	AsyncFileDialog m_ostDialog;
	AsyncFileDialog m_musicDialog;
	AsyncFileDialog m_rulesExportDialog;
	AsyncFileDialog m_rulesImportDialog;
	std::vector<UserMusic::Entry> m_music;
	int m_musicVersion = -1;
	char m_musicPack[32] = "My Music";
	char m_musicStatus[224] = {};
	bool m_openRulePopup = false;
	JukeboxView m_jukebox;
	bool m_dropRegistered = false;
};
