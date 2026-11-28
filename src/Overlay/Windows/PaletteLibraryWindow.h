#pragma once

#include "Core/BackgroundJob.h"
#include "Overlay/Framework/IWindow.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"
#include "Overlay/Widgets/CharaPreview.h"
#include "Overlay/Widgets/PaletteThumbnails.h"
#include "Palette/PaletteCatalog.h"

#include <atomic>
#include <string>
#include <vector>

class PaletteLibraryWindow : public IWindow
{
public:
	PaletteLibraryWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	static constexpr int kPlayers = 2;

	void StartScan();
	void TakeScan();
	void SortCharacter(PaletteCatalog::Character& character);
	void SortAllCharacters();
	void ApplyPendingMove();
	void EnsureActiveCharacter();
	void FindSelected();
	void ReadWorn();

	void DrawToolbar();
	void DrawCharacterList(float width, float height);
	void DrawCharacterRow(const PaletteCatalog::Character& character, int matchingCount, float textWidth);
	void DrawCharacterThumb(const PaletteCatalog::Character& character, const ImVec2& box);
	void DrawRightPane(float height);
	void DrawCards(const PaletteCatalog::Character& character);
	void DrawRow(const PaletteCatalog::Character& character, int first, int end, const ImVec2& cell);
	void DrawCard(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette, const ImVec2& cell);
	void DrawCardMenu(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette);
	void DrawBadge(ImDrawList* draw, int chara, const char* file, const ImVec2& corner, float width) const;

	void DrawDetails();
	void DrawPreviews(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette);
	void DrawPosePicker(int chara);
	void DrawWearButtons(const PaletteCatalog::Character& character, const PaletteCatalog::Palette& palette);

	const PaletteCatalog::Character* ActiveCharacter() const;
	void CollectMatches(const PaletteCatalog::Character& character);
	int CountMatches(const PaletteCatalog::Character& character) const;
	bool IsWorn(int chara, const char* file) const;

	std::vector<PaletteCatalog::Character> m_characters;
	std::vector<PaletteCatalog::Character> m_scanned;
	std::vector<const PaletteCatalog::Palette*> m_matches;

	BackgroundJob m_scanJob;
	std::atomic<bool> m_wantsScan = false;
	bool m_scanStarted = false;

	PaletteThumbnails m_thumbnails;
	CharaArtThumbnails m_charaArt;
	CharaPreview m_preview;
	int m_previewChara = -1;
	int m_previewFrame = 0;
	bool m_showDoppel = false;
	uint8_t m_previewPalette[PaletteFile::kBytes] = {};

	int m_activeChara = -1;
	const PaletteCatalog::Character* m_selectedCharacter = nullptr;
	const PaletteCatalog::Palette* m_selected = nullptr;
	int m_selectedChara = -1;
	std::string m_selectedFile;

	int m_pendingMoveChara = -1;
	std::string m_pendingMoveFrom;
	std::string m_pendingMoveTo;

	int m_wornChara[kPlayers] = { -1, -1 };
	const char* m_wornFile[kPlayers] = {};

	char m_filter[64] = {};
};
