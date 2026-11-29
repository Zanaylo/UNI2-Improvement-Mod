#pragma once

#include "Network/PaletteHub/PaletteHubJob.h"
#include "Network/PaletteHub/PaletteHubProtocol.h"
#include "Palette/PaletteCatalog.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

class PalettePackPublisher
{
public:
	PalettePackPublisher();

	void DrawButton(const std::vector<PaletteCatalog::Character>& characters);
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
	};

	using Job = PaletteHubJob<Outcome>;

	void TakeOutcome();
	void DrawPopup(const std::vector<PaletteCatalog::Character>& characters);
	void DrawForm(const std::vector<PaletteCatalog::Character>& characters);
	void DrawCharacterList(const std::vector<PaletteCatalog::Character>& characters);
	void DrawProgress();
	void DrawResult();
	void StartPublish(const std::vector<PaletteCatalog::Character>& characters);

	int SelectedCount(const std::vector<PaletteCatalog::Character>& characters) const;
	std::vector<Source> SelectedSources(const std::vector<PaletteCatalog::Character>& characters) const;
	std::string ResultText() const;

	Job m_job;
	std::set<int> m_excluded;
	bool m_hasResult = false;
	Outcome m_result;
	std::string m_startError;

	char m_name[32] = {};
	char m_description[200] = {};
};
