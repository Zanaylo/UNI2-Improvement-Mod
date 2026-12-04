#pragma once

#include "Network/PaletteHub/PaletteHubJob.h"
#include "Network/PaletteHub/PaletteHubProtocol.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"
#include "Overlay/Widgets/PaletteCreditField.h"
#include "Overlay/Widgets/PaletteThumbnails.h"
#include "Palette/PaletteCatalog.h"
#include "Palette/PaletteLocalPacks.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

class OnlinePalettesView
{
public:
	struct LocalPalette
	{
		std::string file;
		std::string title;
		std::string creator;
	};

	OnlinePalettesView();

	void Draw(int suggestedChara, const std::vector<PaletteCatalog::Character>& localCharacters);
	void DrawPublishButton(int chara, const std::vector<LocalPalette>& palettes);
	void Release();

	bool TakeLibraryChange();

private:
	enum class Listing
	{
		Newest,
		PopularCharacter,
		PopularAll,
		Packs,
		Mine,
		Reported,
	};

	enum class Task
	{
		None,
		LoadPalettes,
		LoadPacks,
		OpenPack,
		Publish,
		Update,
		Quota,
		Download,
		DownloadPack,
		Report,
		Remove,
		RemovePack,
		Restore,
	};

	struct Entry
	{
		PaletteHubProtocol::Item item;
		int chara = -1;
		std::vector<uint8_t> colours;
	};

	struct PackEntry
	{
		PaletteHubProtocol::Pack pack;
		int chara = -1;
		std::vector<uint8_t> colours;
	};

	struct Outcome
	{
		Task task = Task::None;
		bool ok = false;
		PaletteHubProtocol::Error error;
		std::vector<Entry> entries;
		std::vector<PackEntry> packs;
		PaletteHubProtocol::PackDetail detail;
		PaletteHubProtocol::Item updated;
		bool more = false;
		std::string itemId;
		std::string packName;
		std::string packDescription;
		std::vector<PaletteLocalPacks::Item> packItems;
		uint64_t downloads = 0;
		int saved = 0;
		int alreadyHad = 0;
		int failed = 0;
		int total = 0;
		std::set<int> charas;
	};

	using Job = PaletteHubJob<Outcome>;

	void EnsureCharacters(int suggestedChara);
	void RefreshLocalSteamId();
	void TakeOutcome();
	void ApplyOutcome(Outcome& outcome);
	void ApplyDownload(const Outcome& outcome);
	void ApplyPublish(const Outcome& outcome);
	std::string PublishSummary(const Outcome& outcome) const;
	void SetStatus(const std::string& text, bool isError);

	bool Run(Task task, const char* busyText, PaletteHubSignIn signIn, Job::Work work);

	void StartLoad();
	void StartLoadPalettes();
	void StartLoadReported();
	void StartLoadPacks();
	void StartLoadPackPalettes();
	void StartOpenPack(const std::string& id);
	void StartPublish(int chara, const std::vector<LocalPalette>& palettes);
	void StartUpdate(const Entry& entry, const LocalPalette& replacement);
	void StartQuota();
	void StartDownload(const Entry& entry);
	void StartDownloadPack();
	void StartReport(const Entry& entry);
	void StartRemove(const Entry& entry);
	void StartRemovePack();
	void StartRestore(const Entry& entry);
	void StartConfirmed(Task task);
	void DropEntry(const std::string& id);

	void DrawToolbar();
	void DrawCharacterSidebar(float width, float height);
	void DrawCharacterRow(int chara);
	void DrawCharacterThumb(int chara, const ImVec2& box);
	void SelectCharacter(int chara);
	void DrawListingChoice();
	void DrawSearch();
	void DrawPackSort();
	void DrawStatus();
	void DrawCards();
	void DrawPaletteCards();
	void DrawPackCards();
	void DrawPackHeader();
	void DrawPackFilter();
	void DrawPager();
	void DrawDetails(float height, const std::vector<PaletteCatalog::Character>& localCharacters);
	void DrawEntryActions(const Entry& entry, const std::vector<PaletteCatalog::Character>& localCharacters);
	void DrawUpdatePopup(const Entry& entry, const std::vector<PaletteCatalog::Character>& localCharacters);
	void DrawPublishPopup();
	void DrawConfirm(const char* popup, const char* question, const char* confirmLabel, Task task);

	const Entry* Selected() const;
	bool IsMine(const std::string& authorId) const;
	bool CanReport(const Entry& entry) const;
	bool BrowsingPacks() const;
	std::string PackFilterChara() const;
	std::vector<std::string> CharaFolders() const;

	Job m_job;
	Task m_running = Task::None;

	PaletteThumbnails m_thumbnails;
	CharaArtThumbnails m_portraits;
	std::vector<std::string> m_charaNames;
	std::vector<Entry> m_entries;
	std::vector<PackEntry> m_packs;
	std::set<std::string> m_downloaded;
	std::set<std::string> m_reported;

	Listing m_listing = Listing::Newest;
	int m_chara = -1;
	int m_mineChara = -1;
	int m_page = 0;
	bool m_more = false;
	bool m_loaded = false;
	int m_selected = -1;
	bool m_libraryChanged = false;
	bool m_admin = false;
	bool m_hasAdminKey = false;
	bool m_adminKeyChecked = false;
	bool m_quotaAsked = false;
	std::string m_localSteamId;

	bool m_packsPopular = false;
	bool m_packOpen = false;
	int m_packListPage = 0;
	int m_packFilter = -1;
	PaletteHubProtocol::PackDetail m_pack;

	Task m_lastTask = Task::None;
	std::string m_status;
	bool m_statusIsError = false;

	char m_query[32] = {};
	char m_packQuery[32] = {};
	char m_charaFilter[64] = {};
	std::string m_updateFile;
	std::string m_updateTitle;

	PaletteCreditField m_credit;
	int m_publishChara = -1;
	std::vector<LocalPalette> m_publishPalettes;
};
