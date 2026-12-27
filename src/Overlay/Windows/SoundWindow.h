#pragma once

#include "Core/AsyncFileDialog.h"
#include "Game/Audio/CharaSounds.h"
#include "Overlay/Framework/IWindow.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"
#include "Overlay/Widgets/CoverArt.h"

#include <string>
#include <vector>

class SoundWindow : public IWindow
{
public:
	SoundWindow(const std::string& title, bool closable, ImGuiWindowFlags windowFlags = 0);

protected:
	void BeforeDraw() override;
	void Draw() override;
	void OnClosed() override;

private:
	enum class Category
	{
		Voices,
		SoundEffects,
		All,
	};

	void DrawReplace();
	void DrawOwnerSidebar(float width, float height);
	void DrawOwnerRow(int owner);
	void DrawOwnerMenu(int owner);
	void DrawOwnerHeader();
	void DrawCategoryBar();
	void DrawFilterStrip();
	void DrawList(float height);
	void DrawRow(int index);
	void DrawNewPack();
	void DrawBatchConfirm();
	void DrawBatchButton();

	void DrawPacks();
	void DrawRemovePack();
	void DrawAnnouncers();
	void DrawAnnouncerPicks();
	void DrawHowTo();

	void DrawChooser(const char* label, int owner);
	void DrawGetVoice();
	void PickUniFolder();
	void TakeUniFolder(const std::string& picked);
	void DrawOwnerThumb(int owner, const ImVec2& box);

	void SelectOwner(int owner);
	void UpdateVisible();
	void Reload();
	void AskForPack(int index);
	void AskForBatch();
	void PlanBatch(const std::vector<std::string>& files);
	void OpenBatchDialog();

	void ClickRow(int index);
	void SelectOnly(int index);
	void SelectRange(int anchor, int index);
	void SetSelected(int index, bool selected);
	void ClearSelection();
	bool IsSelected(int index) const;
	std::vector<int> SelectedIndices() const;
	void PumpDialogs();

	bool MatchesCategory(bool shared) const;
	bool Wanted(int index) const;

	CharaArtThumbnails m_portraits;
	CoverArt m_art;

	AsyncFileDialog m_import;
	AsyncFileDialog m_export;
	AsyncFileDialog m_replace;
	AsyncFileDialog m_replaceMany;
	AsyncFileDialog m_save;
	AsyncFileDialog m_uni;
	AsyncFileDialog m_announcers;

	std::vector<int> m_visible;
	std::vector<char> m_selected;
	std::vector<CharaSounds::Swap> m_batch;
	std::vector<std::string> m_groups;

	std::string m_exporting;
	std::string m_removing;
	std::string m_groupFilter;
	std::string m_visibleGroup;

	int m_replacing = -1;
	int m_saving = -1;
	int m_wanted = -1;
	int m_chara = 0;
	int m_selectedRow = -1;
	int m_selectionCount = 0;
	int m_batchUnusedFiles = 0;
	int m_batchUntouched = 0;

	Category m_category = Category::Voices;
	Category m_visibleCategory = Category::Voices;
	bool m_onlyReplaced = false;
	bool m_visibleOnlyReplaced = false;

	int m_voiceCount = 0;
	int m_sfxCount = 0;
	int m_visibleFor = -1;
	int m_visibleChara = -1;
	long m_revision = -1;
	long m_visibleRevision = -1;

	bool m_importing = false;
	bool m_mbtlImporting = false;
	bool m_askPack = false;
	bool m_askBatch = false;
	bool m_batchWanted = false;

	char m_packName[64] = {};
	char m_ownerFilter[64] = {};
	char m_visibleFilter[64] = {};
	char m_filter[64] = {};
	char m_status[192] = {};
};
