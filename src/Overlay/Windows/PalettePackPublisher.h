#pragma once

#include "Network/PaletteHub/PaletteHubJob.h"
#include "Network/PaletteHub/PaletteHubProtocol.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"
#include "Overlay/Widgets/PaletteCreditField.h"
#include "Overlay/Widgets/PaletteThumbnails.h"
#include "Palette/PaletteCatalog.h"

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

class PalettePackPublisher
{
public:
	PalettePackPublisher();

	void DrawButton(const std::vector<PaletteCatalog::Character>& characters, PaletteThumbnails& thumbnails,
		CharaArtThumbnails& portraits, int suggestedPack = -1);
	void Release();

private:
	struct Outcome
	{
		bool ok = false;
		bool cancelled = false;
		PaletteHubProtocol::Error error;
		uint64_t added = 0;
		uint64_t skipped = 0;
		int sent = 0;
		int total = 0;
	};

	struct Source
	{
		std::string chara;
		std::string title;
		std::string path;
		std::string companionPath;
		std::string creator;
	};

	using Job = PaletteHubJob<Outcome>;
	using PaletteKey = std::pair<int, std::string>;

	void TakeOutcome();
	void ApplySavedPack(int packIndex, const std::vector<PaletteCatalog::Character>& characters);
	void EnsureFocusedCharacter(const std::vector<PaletteCatalog::Character>& characters);
	void SaveCurrentAsLocalPack(const std::vector<PaletteCatalog::Character>& characters);
	void DrawPopup(const std::vector<PaletteCatalog::Character>& characters, PaletteThumbnails& thumbnails,
		CharaArtThumbnails& portraits);
	void DrawForm(const std::vector<PaletteCatalog::Character>& characters, PaletteThumbnails& thumbnails,
		CharaArtThumbnails& portraits);
	void DrawSavedPackBar(const std::vector<PaletteCatalog::Character>& characters, int selectedCount);
	void DrawCharacterColumn(const std::vector<PaletteCatalog::Character>& characters, CharaArtThumbnails& portraits,
		float width, float height);
	void DrawCharacterThumb(const PaletteCatalog::Character& character, CharaArtThumbnails& portraits,
		const ImVec2& box);
	void DrawPaletteColumn(const PaletteCatalog::Character* focused, PaletteThumbnails& thumbnails, float height);
	void DrawProgress();
	void DrawResult();
	void StartPublish(const std::vector<PaletteCatalog::Character>& characters);

	bool IsIncluded(int chara, const std::string& file) const;
	void SetIncluded(int chara, const std::string& file, bool included);
	void SetVisibleIncluded(const std::vector<PaletteCatalog::Character>& characters, bool included);
	int SelectedCount(const std::vector<PaletteCatalog::Character>& characters, int* outCharacters = nullptr) const;
	std::vector<Source> SelectedSources(const std::vector<PaletteCatalog::Character>& characters) const;
	static std::vector<std::string> CreatorsOf(const std::vector<Source>& sources);
	std::string ResultText() const;

	Job m_job;
	std::set<PaletteKey> m_excluded;
	int m_sourcePack = -1;
	int m_focusedChara = -1;
	bool m_hasResult = false;
	Outcome m_result;
	std::string m_startError;
	std::string m_localSavedNotice;

	char m_name[32] = {};
	char m_description[200] = {};
	char m_filter[64] = {};
	PaletteCreditField m_credit;
};
