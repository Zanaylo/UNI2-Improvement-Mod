#pragma once

#include "Game/Replays/ReplayFiles.h"
#include "Overlay/Framework/IWindow.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"

#include <cstdint>
#include <string>
#include <vector>

class ReplaysWindow : public IWindow
{
public:
	ReplaysWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	struct Entry
	{
		std::string file;
		std::string path;
		SYSTEMTIME time = {};
		int chara[2] = { -1, -1 };
		std::string player[2];
		int winner = -1;
		int version = 0;
		int matchNumber = 0;
		uint64_t fileBytes = 0;
		bool locked = false;
		bool hasTime = false;
		bool headerRead = false;
	};

	void SyncFiles();
	void ParsePendingHeaders();
	void RebuildFilter();

	bool MatchesFilter(const Entry& entry) const;
	bool SideMatches(const Entry& entry, int side, const char* nameNeedle, int charaFilter) const;

	void DrawToolbar();
	void DrawPatchWarning();
	void DrawAccounts();
	void DrawFilterBar();
	void DrawCharaFilter(const char* id, int& selected);
	void DrawTable(float height);
	void DrawPlayerCell(int chara, const std::string& name, bool winner, bool faceLeft);
	void DrawRow(const Entry& entry, int rowIndex, bool canPlay, bool readable);
	void DrawFooter();

	void StartReplay(const std::string& path);
	void ImportReplay(const std::string& path);

	CharaArtThumbnails m_portraits;
	std::vector<Entry> m_entries;
	std::vector<int> m_visible;

	int m_revision = -1;
	size_t m_parsed = 0;
	bool m_filterDirty = true;

	char m_playerA[64] = {};
	char m_playerB[64] = {};
	int m_charaA = -1;
	int m_charaB = -1;
};
