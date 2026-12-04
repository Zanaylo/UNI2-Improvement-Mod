#include "Overlay/Windows/OnlinePalettesView.h"

#include "Core/FileSystem.h"
#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Game/Audio/MusicAlbums.h"
#include "Game/Tables/CharaTables.h"
#include "Network/PaletteHub/PaletteHubFiles.h"
#include "Network/Steam/SteamInterfaces.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/PaletteCardFace.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Windows/PaletteHubMessages.h"
#include "Palette/PaletteFile.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteManager.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace {

constexpr float kSidebarWidth = 220.0f;
constexpr float kRowThumbWidth = 56.0f;
constexpr float kRowThumbHeight = 42.0f;
constexpr float kRounding = 4.0f;
constexpr float kCharaComboWidth = 160.0f;
constexpr float kSearchWidth = 200.0f;
constexpr float kDetailsShare = 0.40f;
constexpr float kMinDetailsWidth = 280.0f;
constexpr float kMaxDetailsWidth = 480.0f;
constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);
const ImVec4 kPlaceholderFill(0.18f, 0.18f, 0.22f, 1.0f);
constexpr const char* kRemovePopup = "##remove-online-palette";
constexpr const char* kRemovePackPopup = "##remove-online-pack";
constexpr const char* kReportPopup = "##report-online-palette";
constexpr const char* kUpdatePopup = "###update-online-palette";
constexpr const char* kPublishPopup = "###publish-online-palette";
constexpr float kUpdatePopupWidth = 520.0f;
constexpr float kUpdateGridHeight = 280.0f;

bool Holds(const std::string& text, const char* needle)
{
	if (needle[0] == '\0')
		return true;

	const size_t length = strlen(needle);

	if (text.size() < length)
		return false;

	for (size_t at = 0; at + length <= text.size(); ++at)
	{
		if (_strnicmp(text.c_str() + at, needle, length) == 0)
			return true;
	}

	return false;
}

bool ShowsCredit(const PaletteHubProtocol::Item& item)
{
	return !item.credit.empty() && _stricmp(item.credit.c_str(), item.author.c_str()) != 0;
}

int CharaOf(const std::vector<std::string>& names, const std::string& name)
{
	const auto found = std::find(names.begin(), names.end(), name);
	return found == names.end() ? -1 : static_cast<int>(found - names.begin());
}

std::vector<uint8_t> ReadOptional(const std::string& path)
{
	std::vector<uint8_t> bytes;

	if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
		ReadWholeFile(path, bytes);

	return bytes;
}

std::vector<std::string> AuthorsOf(const std::vector<OnlinePalettesView::LocalPalette>& palettes)
{
	std::vector<std::string> authors;
	authors.reserve(palettes.size());

	for (const OnlinePalettesView::LocalPalette& palette : palettes)
		authors.push_back(palette.creator);

	return authors;
}

bool ParseColours(const std::vector<uint8_t>& file, std::vector<uint8_t>& colours)
{
	colours.resize(PaletteFile::kBytes);
	PaletteFile::Info info = {};

	return PaletteFile::Parse(file.data(), file.size(), colours.data(), info);
}

template <typename Entry>
std::vector<Entry> ToEntries(std::vector<PaletteHubProtocol::Item>& items, const std::vector<std::string>& names)
{
	std::vector<Entry> entries;

	for (PaletteHubProtocol::Item& item : items)
	{
		Entry entry;

		if (!ParseColours(item.file, entry.colours))
			continue;

		entry.chara = CharaOf(names, item.chara);
		entry.item = std::move(item);
		entries.push_back(std::move(entry));
	}

	return entries;
}

ImGuiCol HighlightOf(bool selected, bool hovered)
{
	if (selected)
		return ImGuiCol_Header;

	return hovered ? ImGuiCol_HeaderHovered : PaletteCardFace::kNoHighlight;
}

bool StartsNewRow(int index, int columns)
{
	return index % columns == 0;
}

int ColumnsFor(const ImVec2& cell)
{
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const int fits = static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cell.x + spacing));
	return fits > 0 ? fits : 1;
}

}

OnlinePalettesView::OnlinePalettesView()
	: m_job("online palettes")
{
}

void OnlinePalettesView::Release()
{
	m_job.Abandon();

	m_thumbnails.Release();
	m_portraits.Release();
	m_entries.clear();
	m_entries.shrink_to_fit();
	m_packs.clear();
	m_packs.shrink_to_fit();
	m_pack = PaletteHubProtocol::PackDetail();
	m_charaNames.clear();
	m_downloaded.clear();
	m_reported.clear();

	m_loaded = false;
	m_packOpen = false;
	m_mineChara = -1;
	m_selected = -1;
	m_localSteamId.clear();
	m_status.clear();
	m_lastTask = Task::None;
	m_running = Task::None;
	m_quotaAsked = false;
	m_charaFilter[0] = '\0';
	m_updateFile.clear();
	m_updateTitle.clear();
}

bool OnlinePalettesView::TakeLibraryChange()
{
	const bool changed = m_libraryChanged;
	m_libraryChanged = false;
	return changed;
}

void OnlinePalettesView::EnsureCharacters(int suggestedChara)
{
	if (!m_charaNames.empty())
		return;

	for (int chara = 0; chara < CharaTables::GetCharaCount(); ++chara)
		m_charaNames.push_back(PaletteManager::GetCharaName(chara));

	const int count = static_cast<int>(m_charaNames.size());

	if (m_chara < 0 || m_chara >= count)
		m_chara = suggestedChara >= 0 && suggestedChara < count ? suggestedChara : 0;

	RefreshLocalSteamId();
}

void OnlinePalettesView::RefreshLocalSteamId()
{
	const uint64_t steamId = SteamInterfaces::GetLocalSteamId();

	if (steamId != 0)
	{
		m_localSteamId = std::to_string(steamId);
		return;
	}

	const std::string& sessionSteamId = PaletteHubSession::Current().steamId;

	if (!sessionSteamId.empty())
		m_localSteamId = sessionSteamId;
}

std::vector<std::string> OnlinePalettesView::CharaFolders() const
{
	std::vector<std::string> folders;

	for (int chara = 0; chara < static_cast<int>(m_charaNames.size()); ++chara)
		folders.push_back(PaletteLibrary::FolderFor(chara));

	return folders;
}

void OnlinePalettesView::SetStatus(const std::string& text, bool isError)
{
	m_status = text;
	m_statusIsError = isError;
}

bool OnlinePalettesView::Run(Task task, const char* busyText, PaletteHubSignIn signIn, Job::Work work)
{
	const Job::Start start = m_job.Run(signIn, [task, work = std::move(work)](const PaletteHubClient& client,
		const std::string& token, Outcome& outcome, PaletteHubProgress& progress)
	{
		outcome.task = task;
		work(client, token, outcome, progress);
	});

	if (start == Job::Start::NoSteam)
	{
		SetStatus(PaletteHubMessages::NoSteam(), true);
		return false;
	}

	if (start != Job::Start::Started)
		return false;

	m_running = task;

	if (busyText == nullptr)
		return true;

	m_lastTask = task;
	SetStatus(busyText, false);
	return true;
}

bool OnlinePalettesView::BrowsingPacks() const
{
	return m_listing == Listing::Packs && !m_packOpen;
}

std::string OnlinePalettesView::PackFilterChara() const
{
	if (m_packFilter < 0 || m_packFilter >= static_cast<int>(m_pack.characters.size()))
		return std::string();

	return m_pack.characters[m_packFilter].chara;
}

void OnlinePalettesView::StartLoad()
{
	if (m_chara < 0)
		return;

	if (m_listing == Listing::Reported)
		StartLoadReported();
	else if (m_listing != Listing::Packs)
		StartLoadPalettes();
	else if (m_packOpen)
		StartLoadPackPalettes();
	else
		StartLoadPacks();
}

void OnlinePalettesView::StartLoadPalettes()
{
	const Listing listing = m_listing;
	const bool mine = listing == Listing::Mine;
	const std::string query = (listing == Listing::Newest || mine) ? std::string(m_query) : std::string();
	std::string authorId;
	std::string chara;

	if (mine)
	{
		RefreshLocalSteamId();

		if (m_localSteamId.empty())
		{
			m_entries.clear();
			m_more = false;
			m_selected = -1;
			m_loaded = true;
			SetStatus(PaletteHubMessages::NoSteam(), true);
			return;
		}

		authorId = m_localSteamId;

		if (m_mineChara >= 0 && m_mineChara < static_cast<int>(m_charaNames.size()) && query.empty())
			chara = m_charaNames[m_mineChara];
	}
	else
	{
		const bool everyCharacter = listing == Listing::PopularAll || !query.empty();
		chara = everyCharacter ? std::string() : m_charaNames[m_chara];
	}

	const int page = m_page;
	const std::vector<std::string> names = m_charaNames;

	m_loaded = Run(Task::LoadPalettes, Tr("Loading palettes..."), PaletteHubSignIn::None,
		[listing, mine, chara, query, authorId, page, names](const PaletteHubClient& client, const std::string&,
			Outcome& outcome, PaletteHubProgress&)
	{
		PaletteHubProtocol::Page found;

		outcome.ok = (listing == Listing::Newest || mine)
			? client.Newest(chara, query, page, found, outcome.error, authorId)
			: client.Popular(chara, found, outcome.error);

		outcome.more = found.more;
		outcome.entries = ToEntries<Entry>(found.items, names);
	});
}

void OnlinePalettesView::StartLoadReported()
{
	const int page = m_page;
	const std::vector<std::string> names = m_charaNames;

	m_loaded = Run(Task::LoadPalettes, Tr("Loading palettes..."), PaletteHubSignIn::Required,
		[page, names](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		PaletteHubProtocol::Page found;

		outcome.ok = client.Reported(token, page, found, outcome.error);
		outcome.more = found.more;
		outcome.entries = ToEntries<Entry>(found.items, names);
	});
}

void OnlinePalettesView::StartLoadPacks()
{
	const std::string query = m_packQuery;
	const bool popular = m_packsPopular;
	const int page = m_page;
	const std::vector<std::string> names = m_charaNames;

	m_loaded = Run(Task::LoadPacks, Tr("Loading packs..."), PaletteHubSignIn::None,
		[query, popular, page, names](const PaletteHubClient& client, const std::string&, Outcome& outcome,
			PaletteHubProgress&)
	{
		PaletteHubProtocol::PackPage found;
		outcome.ok = client.Packs(query, popular, page, found, outcome.error);
		outcome.more = found.more;

		for (PaletteHubProtocol::Pack& pack : found.packs)
		{
			PackEntry entry;

			if (!pack.coverFile.empty() && ParseColours(pack.coverFile, entry.colours))
				entry.chara = CharaOf(names, pack.coverChara);

			entry.pack = std::move(pack);
			outcome.packs.push_back(std::move(entry));
		}
	});
}

void OnlinePalettesView::StartLoadPackPalettes()
{
	const std::string id = m_pack.pack.id;
	const std::string chara = PackFilterChara();
	const int page = m_page;
	const std::vector<std::string> names = m_charaNames;

	m_loaded = Run(Task::LoadPalettes, Tr("Loading palettes..."), PaletteHubSignIn::None,
		[id, chara, page, names](const PaletteHubClient& client, const std::string&, Outcome& outcome,
			PaletteHubProgress&)
	{
		PaletteHubProtocol::Page found;
		outcome.ok = client.PackPalettes(id, chara, page, found, outcome.error);
		outcome.more = found.more;
		outcome.entries = ToEntries<Entry>(found.items, names);
	});
}

void OnlinePalettesView::StartOpenPack(const std::string& id)
{
	const std::vector<std::string> names = m_charaNames;

	Run(Task::OpenPack, Tr("Opening the pack..."), PaletteHubSignIn::None,
		[id, names](const PaletteHubClient& client, const std::string&, Outcome& outcome, PaletteHubProgress&)
	{
		PaletteHubProtocol::Page found;

		outcome.ok = client.Pack(id, outcome.detail, outcome.error) &&
			client.PackPalettes(id, "", 0, found, outcome.error);

		outcome.more = found.more;
		outcome.entries = ToEntries<Entry>(found.items, names);
	});
}

void OnlinePalettesView::StartPublish(int chara, const std::vector<LocalPalette>& palettes)
{
	struct Source
	{
		std::string path;
		std::string companionPath;
		std::string title;
		std::string credit;
	};

	std::vector<Source> sources;
	const std::vector<std::string> credits = m_credit.Resolve(AuthorsOf(palettes));

	for (size_t i = 0; i < palettes.size(); ++i)
	{
		sources.push_back({ PaletteLibrary::PathOf(chara, palettes[i].file.c_str()),
			PaletteLibrary::PathOf(chara, PaletteFile::CompanionOf(palettes[i].file).c_str()), palettes[i].title,
			credits[i] });
	}

	const std::string charaName = PaletteManager::GetCharaName(chara);

	Run(Task::Publish, Tr("Publishing..."), PaletteHubSignIn::Required,
		[charaName, sources](const PaletteHubClient& client, const std::string& token, Outcome& outcome,
			PaletteHubProgress& progress)
	{
		outcome.total = static_cast<int>(sources.size());
		progress.total = outcome.total;

		for (const Source& source : sources)
		{
			PaletteHubProtocol::Upload upload{ charaName, source.title, {}, ReadOptional(source.companionPath), source.credit };
			PaletteHubProtocol::Item published;
			PaletteHubProtocol::Error error;

			if (!ReadWholeFile(source.path, upload.file))
				++outcome.failed;
			else if (client.Publish(token, upload, published, error))
				++outcome.saved;
			else if (error.code == PaletteHubMessages::kDuplicate)
				++outcome.alreadyHad;
			else
			{
				outcome.error = error;
				break;
			}

			++progress.done;
		}

		outcome.ok = outcome.error.code.empty();
		PaletteHubSession::RefreshQuota(client, token);
	});
}

void OnlinePalettesView::StartUpdate(const Entry& entry, const LocalPalette& replacement)
{
	if (entry.chara < 0 || replacement.file.empty())
		return;

	const std::string id = entry.item.id;
	const std::string charaName = entry.item.chara;
	const std::string path = PaletteLibrary::PathOf(entry.chara, replacement.file.c_str());
	const std::string companionPath = PaletteLibrary::PathOf(entry.chara,
		PaletteFile::CompanionOf(replacement.file).c_str());
	const std::string title = replacement.title;
	const std::string credit = m_credit.Resolve({ entry.item.credit }).front();

	Run(Task::Update, Tr("Updating palette..."), PaletteHubSignIn::Required,
		[id, charaName, path, companionPath, title, credit](const PaletteHubClient& client, const std::string& token,
			Outcome& outcome, PaletteHubProgress&)
	{
		outcome.itemId = id;
		PaletteHubProtocol::Upload upload{ charaName, title, {}, {}, credit };

		if (!ReadWholeFile(path, upload.file))
		{
			outcome.error.code = PaletteHubMessages::kUnwritable;
			outcome.error.message = Tr("The palette file could not be read.");
			return;
		}

		upload.companion = ReadOptional(companionPath);
		outcome.ok = client.Update(token, id, upload, outcome.updated, outcome.error);
	});
}

void OnlinePalettesView::StartQuota()
{
	m_quotaAsked = true;

	Run(Task::Quota, nullptr, PaletteHubSignIn::Required,
		[](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		PaletteHubSession::RefreshQuota(client, token);
		outcome.ok = true;
	});
}

std::string OnlinePalettesView::PublishSummary(const Outcome& outcome) const
{
	if (!outcome.ok && outcome.saved == 0)
		return PaletteHubMessages::Describe(outcome.error);

	if (!outcome.ok)
	{
		return TrFormat("Stopped after publishing %d of %d: %s", outcome.saved, outcome.total,
			PaletteHubMessages::Describe(outcome.error));
	}

	if (outcome.total == 1 && outcome.saved == 1)
		return Tr("Published. Other players can download it now.");

	if (outcome.total == 1)
		return outcome.alreadyHad == 1 ? Tr("This palette is already online.") : Tr("The palette file could not be read.");

	const int skipped = outcome.alreadyHad + outcome.failed;

	return skipped > 0
		? TrFormat("Published %d palette(s). %d were already online or could not be read.", outcome.saved, skipped)
		: TrFormat("Published %d palette(s).", outcome.saved);
}

void OnlinePalettesView::ApplyPublish(const Outcome& outcome)
{
	SetStatus(PublishSummary(outcome), !outcome.ok || outcome.saved == 0);

	if (outcome.saved > 0 && m_listing == Listing::Newest)
		StartLoad();
}

void OnlinePalettesView::StartDownload(const Entry& entry)
{
	if (entry.chara < 0)
		return;

	const std::string folder = PaletteLibrary::FolderFor(entry.chara);
	const PaletteHubProtocol::Item item = entry.item;
	const int chara = entry.chara;

	Run(Task::Download, Tr("Downloading..."), PaletteHubSignIn::Optional,
		[folder, item, chara](const PaletteHubClient& client, const std::string& token, Outcome& outcome,
			PaletteHubProgress&)
	{
		PaletteHubFiles::LocalCopies copies;
		std::string file;

		outcome.itemId = item.id;
		outcome.downloads = item.downloads;

		const PaletteHubFiles::SaveResult result = PaletteHubFiles::Save(folder, item, copies, file);

		if (result == PaletteHubFiles::SaveResult::Failed)
		{
			outcome.error.code = PaletteHubMessages::kUnwritable;
			return;
		}

		outcome.ok = true;

		if (result == PaletteHubFiles::SaveResult::AlreadyHave)
		{
			outcome.alreadyHad = 1;
			return;
		}

		LOG("palette hub: saved '%s' for %s", file.c_str(), item.chara.c_str());
		outcome.saved = 1;
		outcome.charas.insert(chara);

		PaletteHubProtocol::Error countError;

		if (!token.empty())
			client.CountDownload(token, item.id, outcome.downloads, countError);
	});
}

void OnlinePalettesView::StartDownloadPack()
{
	const PaletteHubProtocol::Pack pack = m_pack.pack;
	const std::vector<std::string> names = m_charaNames;
	const std::vector<std::string> folders = CharaFolders();

	Run(Task::DownloadPack, Tr("Downloading the pack..."), PaletteHubSignIn::Optional,
		[pack, names, folders](const PaletteHubClient& client, const std::string& token, Outcome& outcome,
			PaletteHubProgress& progress)
	{
		progress.total = static_cast<int>(pack.paletteCount);
		outcome.itemId = pack.id;
		outcome.packName = pack.name;
		outcome.packDescription = pack.description;
		outcome.downloads = pack.downloads;

		PaletteHubFiles::LocalCopies copies;

		for (int page = 0; !progress.cancel; ++page)
		{
			PaletteHubProtocol::Page found;

			if (!client.PackPalettes(pack.id, "", page, found, outcome.error))
				return;

			for (const PaletteHubProtocol::Item& item : found.items)
			{
				const int chara = CharaOf(names, item.chara);
				std::string file;

				if (chara < 0)
					continue;

				const PaletteHubFiles::SaveResult result = PaletteHubFiles::Save(folders[chara], item, copies, file);

				if (!file.empty())
					outcome.packItems.push_back({ chara, file });

				if (result == PaletteHubFiles::SaveResult::AlreadyHave)
					++outcome.alreadyHad;

				if (result != PaletteHubFiles::SaveResult::Saved)
					continue;

				++outcome.saved;
				outcome.charas.insert(chara);
			}

			progress.done += static_cast<int>(found.items.size());

			if (!found.more)
				break;
		}

		LOG("palette hub: saved %d palette(s) of pack %s", outcome.saved, pack.id.c_str());
		outcome.ok = true;

		PaletteHubProtocol::Error countError;

		if (!token.empty())
			client.CountPackDownload(token, pack.id, outcome.downloads, countError);
	});
}

void OnlinePalettesView::StartReport(const Entry& entry)
{
	const std::string id = entry.item.id;

	Run(Task::Report, Tr("Sending the report..."), PaletteHubSignIn::Required,
		[id](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		outcome.itemId = id;
		outcome.ok = client.Report(token, id, outcome.error);
	});
}

void OnlinePalettesView::StartRemove(const Entry& entry)
{
	const std::string id = entry.item.id;

	Run(Task::Remove, Tr("Deleting..."), PaletteHubSignIn::Required,
		[id](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		outcome.itemId = id;
		outcome.ok = client.Remove(token, id, outcome.error);

		if (outcome.ok)
			PaletteHubSession::RefreshQuota(client, token);
	});
}

void OnlinePalettesView::StartRestore(const Entry& entry)
{
	const std::string id = entry.item.id;

	Run(Task::Restore, Tr("Restoring..."), PaletteHubSignIn::Required,
		[id](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		outcome.itemId = id;
		outcome.ok = client.Restore(token, id, outcome.error);
	});
}

void OnlinePalettesView::StartConfirmed(Task task)
{
	if (task == Task::RemovePack)
	{
		StartRemovePack();
		return;
	}

	const Entry* const entry = Selected();

	if (entry == nullptr)
		return;

	if (task == Task::Report)
		StartReport(*entry);
	else
		StartRemove(*entry);
}

void OnlinePalettesView::DropEntry(const std::string& id)
{
	m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
		[&id](const Entry& entry) { return entry.item.id == id; }), m_entries.end());
	m_thumbnails.ForgetPalettes();
	m_selected = m_entries.empty() ? -1 : 0;
}

void OnlinePalettesView::StartRemovePack()
{
	const std::string id = m_pack.pack.id;

	Run(Task::RemovePack, Tr("Deleting..."), PaletteHubSignIn::Required,
		[id](const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress&)
	{
		outcome.itemId = id;
		outcome.ok = client.RemovePack(token, id, outcome.error);

		if (outcome.ok)
			PaletteHubSession::RefreshQuota(client, token);
	});
}

void OnlinePalettesView::TakeOutcome()
{
	Outcome outcome;

	if (!m_job.Take(outcome))
		return;

	m_running = Task::None;
	m_admin = PaletteHubSession::Current().admin;

	if (outcome.task == Task::Quota)
		return;

	if (outcome.error.code == PaletteHubMessages::kUnauthorized)
		PaletteHubSession::Forget();

	if (outcome.task == Task::Publish)
	{
		ApplyPublish(outcome);
		return;
	}

	if (outcome.saved > 0 || outcome.alreadyHad > 0)
		ApplyDownload(outcome);

	if (!outcome.ok)
	{
		SetStatus(PaletteHubMessages::Describe(outcome.error), true);
		return;
	}

	ApplyOutcome(outcome);
}

void OnlinePalettesView::ApplyDownload(const Outcome& outcome)
{
	m_downloaded.insert(outcome.itemId);
	m_libraryChanged = m_libraryChanged || outcome.saved > 0;

	for (const int chara : outcome.charas)
		PaletteLibrary::Rescan(chara);
}

void OnlinePalettesView::ApplyOutcome(Outcome& outcome)
{
	switch (outcome.task)
	{
	case Task::LoadPalettes:
		m_thumbnails.ForgetPalettes();
		m_entries = std::move(outcome.entries);
		m_more = outcome.more;
		m_selected = m_entries.empty() ? -1 : 0;

		if (m_entries.empty() && m_listing == Listing::Reported)
		{
			SetStatus(Tr("No reported palettes."), false);
		}
		else if (m_entries.empty())
		{
			SetStatus(m_listing == Listing::Mine && m_query[0] == '\0' && m_mineChara < 0
				? Tr("You have not published any palettes yet.")
				: Tr("No palettes here yet."), false);
		}
		else
		{
			SetStatus(std::string(), false);
		}

		return;

	case Task::LoadPacks:
		m_thumbnails.ForgetPalettes();
		m_packs = std::move(outcome.packs);
		m_more = outcome.more;
		SetStatus(m_packs.empty() ? Tr("No packs here yet.") : std::string(), false);
		return;

	case Task::OpenPack:
		m_thumbnails.ForgetPalettes();
		m_pack = std::move(outcome.detail);
		m_entries = std::move(outcome.entries);
		m_more = outcome.more;
		m_packOpen = true;
		m_packFilter = -1;
		m_page = 0;
		m_selected = m_entries.empty() ? -1 : 0;
		SetStatus(std::string(), false);
		return;

	case Task::Download:
		for (Entry& entry : m_entries)
		{
			if (entry.item.id == outcome.itemId)
				entry.item.downloads = outcome.downloads;
		}

		SetStatus(outcome.alreadyHad > 0 ? Tr("You already have this palette.") : Tr("Saved to your palettes."), false);
		return;

	case Task::DownloadPack:
		m_pack.pack.downloads = outcome.downloads;

		if (!outcome.packName.empty() && !outcome.packItems.empty())
		{
			const int localPack = PaletteLocalPacks::CreateOrGet(outcome.packName, outcome.packDescription);
			PaletteLocalPacks::AddItems(localPack, outcome.packItems);
		}

		SetStatus(outcome.alreadyHad > 0
			? TrFormat("Saved %d palette(s) to your palettes. You already had %d.", outcome.saved, outcome.alreadyHad)
			: TrFormat("Saved %d palette(s) to your palettes.", outcome.saved), false);
		return;

	case Task::Update:
		for (Entry& entry : m_entries)
		{
			if (entry.item.id != outcome.itemId)
				continue;

			std::vector<uint8_t> colours;

			if (ParseColours(outcome.updated.file, colours))
				entry.colours = std::move(colours);

			entry.item = std::move(outcome.updated);
			break;
		}

		m_thumbnails.ForgetPalettes();
		SetStatus(Tr("Palette updated."), false);
		return;

	case Task::Report:
		m_reported.insert(outcome.itemId);
		SetStatus(Tr("Palette reported."), false);
		return;

	case Task::Remove:
		DropEntry(outcome.itemId);
		SetStatus(Tr("Deleted from the online library."), false);
		return;

	case Task::Restore:
		DropEntry(outcome.itemId);
		SetStatus(Tr("Palette restored."), false);
		return;

	case Task::RemovePack:
		m_packOpen = false;
		m_page = m_packListPage;
		SetStatus(Tr("Deleted from the online library."), false);
		StartLoad();
		return;

	default:
		return;
	}
}

const OnlinePalettesView::Entry* OnlinePalettesView::Selected() const
{
	if (m_selected < 0 || m_selected >= static_cast<int>(m_entries.size()))
		return nullptr;

	return &m_entries[m_selected];
}

bool OnlinePalettesView::IsMine(const std::string& authorId) const
{
	return !m_localSteamId.empty() && authorId == m_localSteamId;
}

bool OnlinePalettesView::CanReport(const Entry& entry) const
{
	if (m_reported.count(entry.item.id) != 0)
		return false;

	return m_hasAdminKey || !IsMine(entry.item.authorId);
}

void OnlinePalettesView::Draw(int suggestedChara, const std::vector<PaletteCatalog::Character>& localCharacters)
{
	TakeOutcome();
	m_admin = PaletteHubSession::Current().admin;

	if (m_localSteamId.empty())
		RefreshLocalSteamId();

	if (!m_adminKeyChecked)
	{
		m_hasAdminKey = PaletteHubSession::HasAdminKey();
		m_adminKeyChecked = true;
	}

	EnsureCharacters(suggestedChara);

	if (!m_loaded)
		StartLoad();

	m_thumbnails.BeginFrame();
	m_portraits.BeginFrame();

	DrawToolbar();
	DrawStatus();

	const float height = ImGui::GetContentRegionAvail().y;
	const float avail = ImGui::GetContentRegionAvail().x;
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float sidebarWidth = Ui::Scaled(kSidebarWidth);
	const float rightAvail = (std::max)(0.0f, avail - sidebarWidth - spacing);
	const float detailsWidth = (std::min)(Ui::Scaled(kMaxDetailsWidth),
		(std::max)(Ui::Scaled(kMinDetailsWidth), rightAvail * kDetailsShare));
	const float cardsWidth = (std::max)(Ui::Scaled(PaletteCardFace::kCardWidth),
		rightAvail - detailsWidth - spacing);

	DrawCharacterSidebar(sidebarWidth, height);
	ImGui::SameLine();

	if (ImGui::BeginChild("##onlinecards", ImVec2(cardsWidth, height), ImGuiChildFlags_Borders))
		DrawCards();

	ImGui::EndChild();
	ImGui::SameLine();
	DrawDetails(height, localCharacters);
}

void OnlinePalettesView::DrawToolbar()
{
	ImGui::BeginDisabled(m_job.IsBusy());

	DrawListingChoice();

	if (m_listing == Listing::Newest || m_listing == Listing::Mine)
	{
		ImGui::SameLine();
		DrawSearch();
	}

	if (BrowsingPacks())
	{
		ImGui::SameLine();
		DrawPackSort();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Reload")))
		StartLoad();

	ImGui::EndDisabled();
}

void OnlinePalettesView::DrawCharacterSidebar(float width, float height)
{
	if (!ImGui::BeginChild("##onlinecharas", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##onlinecharasearch", Tr("Search character"), m_charaFilter, sizeof(m_charaFilter));

	ImGui::BeginDisabled(m_job.IsBusy());

	if (m_listing == Listing::Mine && m_mineChara >= 0)
	{
		if (ImGui::Button(TrLabel("All characters"), ImVec2(-1.0f, 0.0f)))
		{
			m_mineChara = -1;
			m_query[0] = '\0';
			m_page = 0;
			StartLoad();
		}
	}

	const int count = static_cast<int>(m_charaNames.size());

	for (int chara = 0; chara < count; ++chara)
		DrawCharacterRow(chara);

	ImGui::EndDisabled();
	ImGui::EndChild();
}

void OnlinePalettesView::DrawCharacterThumb(int chara, const ImVec2& box)
{
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + box.x, corner.y + box.y);
	const float rounding = Ui::Scaled(kRounding);

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, rounding);

	if (m_portraits.Draw(draw, chara, corner, box, false))
	{
		draw->AddRect(corner, bottomRight, ImGui::GetColorU32(ModStyle::kCardEdge), rounding);
		ImGui::Dummy(box);
		return;
	}

	draw->AddRectFilled(corner, bottomRight, ImGui::GetColorU32(kPlaceholderFill), rounding);

	const std::string initials = MusicAlbums::Initials(m_charaNames[chara]);
	const ImVec2 size = ImGui::CalcTextSize(initials.c_str());
	draw->AddText(ImVec2(corner.x + (box.x - size.x) * 0.5f, corner.y + (box.y - size.y) * 0.5f),
		ImGui::GetColorU32(ImGuiCol_TextDisabled), initials.c_str());
	ImGui::Dummy(box);
}

void OnlinePalettesView::DrawCharacterRow(int chara)
{
	const std::string& name = m_charaNames[chara];

	if (!Holds(name, m_charaFilter))
		return;

	const bool characterScoped = m_listing == Listing::Newest || m_listing == Listing::PopularCharacter;
	const bool selected = m_listing == Listing::Mine
		? (m_mineChara == chara && m_query[0] == '\0')
		: (characterScoped && chara == m_chara && m_query[0] == '\0');
	const ImVec2 thumb = Ui::Scaled(kRowThumbWidth, kRowThumbHeight);
	const float wrap = (std::max)(Ui::Scaled(80.0f),
		ImGui::GetContentRegionAvail().x - thumb.x - Ui::Scaled(18.0f));

	ImGui::PushID(chara);

	if (ListRow::Begin(selected, thumb.y))
		SelectCharacter(chara);

	DrawCharacterThumb(chara, thumb);
	ImGui::SameLine();

	ImGui::BeginGroup();
	const float offset = (std::max)(0.0f, (thumb.y - ImGui::GetTextLineHeight()) * 0.5f);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + offset);
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
	ImGui::TextUnformatted(name.c_str());
	ImGui::PopTextWrapPos();
	ImGui::EndGroup();

	ImGui::PopID();
}

void OnlinePalettesView::SelectCharacter(int chara)
{
	if (m_listing == Listing::Mine)
	{
		m_mineChara = (m_mineChara == chara && m_query[0] == '\0') ? -1 : chara;
		m_query[0] = '\0';
		m_page = 0;
		StartLoad();
		return;
	}

	const bool changedListing = m_listing == Listing::PopularAll || m_listing == Listing::Packs ||
		m_listing == Listing::Reported;

	if (m_listing == Listing::PopularAll)
	{
		m_listing = Listing::PopularCharacter;
	}
	else if (m_listing == Listing::Packs || m_listing == Listing::Reported)
	{
		m_listing = Listing::Newest;
		m_packOpen = false;
	}

	if (!changedListing && chara == m_chara && m_query[0] == '\0')
		return;

	m_chara = chara;
	m_query[0] = '\0';
	m_page = 0;
	StartLoad();
}

void OnlinePalettesView::DrawListingChoice()
{
	struct Choice
	{
		Listing listing;
		const char* label;
	};

	const Choice choices[] = {
		{ Listing::Newest, TrLabel("Newest") },
		{ Listing::PopularCharacter, TrLabel("Popular") },
		{ Listing::PopularAll, TrLabel("Popular, all characters") },
		{ Listing::Packs, TrLabel("Packs") },
		{ Listing::Mine, TrLabel("Me") },
		{ Listing::Reported, TrLabel("Reported") },
	};

	for (const Choice& choice : choices)
	{
		if (choice.listing == Listing::Reported && !m_hasAdminKey)
			continue;

		if (choice.listing != choices[0].listing)
			ImGui::SameLine();

		if (!ImGui::RadioButton(choice.label, m_listing == choice.listing))
			continue;

		if (choice.listing == Listing::Mine && m_listing == Listing::Mine)
		{
			if (m_mineChara < 0 && m_query[0] == '\0')
				continue;

			m_mineChara = -1;
			m_query[0] = '\0';
			m_page = 0;
			StartLoad();
			continue;
		}

		if (m_listing == choice.listing)
			continue;

		m_listing = choice.listing;
		m_packOpen = false;
		m_mineChara = -1;
		m_page = 0;
		StartLoad();
	}
}

void OnlinePalettesView::DrawSearch()
{
	Ui::SetItemWidth(kSearchWidth);

	const bool entered = ImGui::InputTextWithHint("##onlinesearch", Tr("Search palettes, authors or characters"), m_query,
		sizeof(m_query), ImGuiInputTextFlags_EnterReturnsTrue);

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Search")) || entered)
	{
		m_page = 0;
		StartLoad();
	}
}

void OnlinePalettesView::DrawPackSort()
{
	Ui::SetItemWidth(kSearchWidth);

	const bool entered = ImGui::InputTextWithHint("##packsearch", Tr("Search packs by name or author"), m_packQuery,
		sizeof(m_packQuery), ImGuiInputTextFlags_EnterReturnsTrue);

	ImGui::SameLine();
	bool changed = ImGui::Button(TrLabel("Search##packs")) || entered;

	ImGui::SameLine();

	if (ImGui::RadioButton(TrLabel("Newest##packs"), !m_packsPopular) && m_packsPopular)
	{
		m_packsPopular = false;
		changed = true;
	}

	ImGui::SameLine();

	if (ImGui::RadioButton(TrLabel("Most downloaded"), m_packsPopular) && !m_packsPopular)
	{
		m_packsPopular = true;
		changed = true;
	}

	if (!changed)
		return;

	m_page = 0;
	StartLoad();
}

void OnlinePalettesView::DrawStatus()
{
	const PaletteHubProgress& progress = m_job.Progress();

	if ((m_running == Task::DownloadPack || m_running == Task::Publish) && progress.total.load() > 1)
	{
		const int done = progress.done.load();
		const int total = progress.total.load();
		const std::string text = m_running == Task::Publish
			? TrFormat("Publishing %d of %d...", done, total)
			: TrFormat("Downloading %d of %d...", done, total);

		ImGui::TextDisabled("%s", text.c_str());
		return;
	}

	if (m_status.empty())
	{
		ImGui::Spacing();
		return;
	}

	if (m_statusIsError)
		UiText::Warn("%s", m_status.c_str());
	else
		ImGui::TextDisabled("%s", m_status.c_str());
}

void OnlinePalettesView::DrawCards()
{
	if (BrowsingPacks())
	{
		DrawPackCards();
		DrawPager();
		return;
	}

	if (m_listing == Listing::Packs)
		DrawPackHeader();

	DrawPaletteCards();

	if (m_listing != Listing::PopularCharacter && m_listing != Listing::PopularAll)
		DrawPager();
}

void OnlinePalettesView::DrawPaletteCards()
{
	const ImVec2 cell = PaletteCardFace::CellSize();
	const int columns = ColumnsFor(cell);
	ImDrawList* const draw = ImGui::GetWindowDrawList();

	for (int index = 0; index < static_cast<int>(m_entries.size()); ++index)
	{
		const Entry& entry = m_entries[index];

		if (!StartsNewRow(index, columns))
			ImGui::SameLine();

		ImGui::PushID(index);

		const ImVec2 corner = ImGui::GetCursorScreenPos();

		if (ImGui::InvisibleButton("card", cell))
			m_selected = index;

		const bool hovered = ImGui::IsItemHovered();

		if (hovered)
			ImGui::SetTooltip(Tr("%s\nby %s"), entry.item.name.c_str(), entry.item.author.c_str());

		PaletteCardFace::Draw(draw, m_thumbnails, entry.chara, entry.colours.data(), entry.item.name.c_str(), corner,
			cell, HighlightOf(index == m_selected, hovered));

		ImGui::PopID();
	}
}

void OnlinePalettesView::DrawPackCards()
{
	const ImVec2 cell = PaletteCardFace::CellSize();
	const int columns = ColumnsFor(cell);
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	std::string opened;

	for (int index = 0; index < static_cast<int>(m_packs.size()); ++index)
	{
		const PackEntry& entry = m_packs[index];

		if (!StartsNewRow(index, columns))
			ImGui::SameLine();

		ImGui::PushID(index);

		const ImVec2 corner = ImGui::GetCursorScreenPos();

		if (ImGui::InvisibleButton("pack", cell))
			opened = entry.pack.id;

		const bool hovered = ImGui::IsItemHovered();

		if (hovered)
		{
			ImGui::SetTooltip("%s", TrFormat("%s\nby %s\n%llu palette(s)", entry.pack.name.c_str(),
				entry.pack.author.c_str(), static_cast<unsigned long long>(entry.pack.paletteCount)).c_str());
		}

		PaletteCardFace::Draw(draw, m_thumbnails, entry.chara, entry.colours.empty() ? nullptr : entry.colours.data(),
			entry.pack.name.c_str(), corner, cell, HighlightOf(false, hovered));

		ImGui::PopID();
	}

	if (!opened.empty() && !m_job.IsBusy())
	{
		m_packListPage = m_page;
		StartOpenPack(opened);
	}
}

void OnlinePalettesView::DrawPackHeader()
{
	const PaletteHubProtocol::Pack& pack = m_pack.pack;

	ImGui::BeginDisabled(m_job.IsBusy());

	if (ImGui::Button(TrLabel("Back to packs")))
	{
		m_packOpen = false;
		m_page = m_packListPage;
		StartLoad();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextUnformatted(pack.name.c_str());
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("by %s"), pack.author.c_str());

	ImGui::TextDisabled("%s", TrFormat("%llu palette(s), %llu download(s)",
		static_cast<unsigned long long>(pack.paletteCount), static_cast<unsigned long long>(pack.downloads)).c_str());

	if (!pack.description.empty())
		ImGui::TextWrapped("%s", pack.description.c_str());

	ImGui::BeginDisabled(m_job.IsBusy());

	const bool downloaded = m_downloaded.count(pack.id) != 0;

	if (ImGui::Button(downloaded ? TrLabel("Download pack again") : TrLabel("Download pack")))
		StartDownloadPack();

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Saves every palette of this pack to your palettes."));

	if (IsMine(pack.authorId) || m_admin)
	{
		ImGui::SameLine();
		ImGui::BeginDisabled(m_job.IsBusy());

		if (ImGui::Button(TrLabel("Delete pack")))
			ImGui::OpenPopup(kRemovePackPopup);

		ImGui::EndDisabled();
		DrawConfirm(kRemovePackPopup, Tr("Delete this pack and all its palettes from the online library?"),
			TrLabel("Delete"), Task::RemovePack);
	}

	DrawPackFilter();
	ImGui::Separator();
}

void OnlinePalettesView::DrawPackFilter()
{
	const int count = static_cast<int>(m_pack.characters.size());

	if (count < 2)
		return;

	const auto labelOf = [this](int index)
	{
		if (index < 0)
			return std::string(Tr("All characters"));

		const PaletteHubProtocol::PackCharacter& entry = m_pack.characters[index];
		return entry.chara + " (" + std::to_string(entry.count) + ")";
	};

	Ui::SetItemWidth(kCharaComboWidth);
	ImGui::BeginDisabled(m_job.IsBusy());

	int picked = m_packFilter;

	if (ImGui::BeginCombo("##packfilter", labelOf(m_packFilter).c_str()))
	{
		for (int index = -1; index < count; ++index)
		{
			const bool selected = index == m_packFilter;

			if (ImGui::Selectable(labelOf(index).c_str(), selected))
				picked = index;

			ComboNav::KeepSelectedInView(selected);
		}

		ImGui::EndCombo();
	}

	if (picked == m_packFilter)
		picked = ComboNav::WheelTarget(m_packFilter + 1, count + 1) - 1;

	ImGui::EndDisabled();

	if (picked == m_packFilter)
		return;

	m_packFilter = picked;
	m_page = 0;
	StartLoad();
}

void OnlinePalettesView::DrawPager()
{
	if (m_page == 0 && !m_more)
		return;

	ImGui::Separator();
	ImGui::BeginDisabled(m_job.IsBusy());
	ImGui::BeginDisabled(m_page == 0);

	if (ImGui::Button(TrLabel("Previous")))
	{
		--m_page;
		StartLoad();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("Page %d"), m_page + 1);
	ImGui::SameLine();
	ImGui::BeginDisabled(!m_more);

	if (ImGui::Button(TrLabel("Next")))
	{
		++m_page;
		StartLoad();
	}

	ImGui::EndDisabled();
	ImGui::EndDisabled();
}

void OnlinePalettesView::DrawDetails(float height, const std::vector<PaletteCatalog::Character>& localCharacters)
{
	if (!ImGui::BeginChild("##onlinedetails", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	const Entry* const entry = BrowsingPacks() ? nullptr : Selected();

	if (entry == nullptr)
	{
		ImGui::TextWrapped("%s", BrowsingPacks() ? Tr("Pick a pack to open it.") : Tr("Pick a palette to see it here."));
		ImGui::EndChild();
		return;
	}

	ImGui::TextDisabled("%s", entry->item.chara.c_str());
	ImGui::TextWrapped("%s", entry->item.name.c_str());
	ImGui::TextDisabled(Tr("by %s"), entry->item.author.c_str());

	if (ShowsCredit(entry->item))
		ImGui::TextDisabled(Tr("Credits: %s"), entry->item.credit.c_str());

	if (!entry->item.packName.empty() && !m_packOpen)
		ImGui::TextDisabled(Tr("From the pack %s"), entry->item.packName.c_str());

	if (!entry->item.description.empty())
		ImGui::TextWrapped("%s", entry->item.description.c_str());

	ImGui::TextDisabled("%s", TrFormat("%llu download(s)", static_cast<unsigned long long>(entry->item.downloads)).c_str());

	if (entry->item.reports > 0)
		ImGui::TextDisabled("%s", TrFormat("%llu report(s)", static_cast<unsigned long long>(entry->item.reports)).c_str());

	if (entry->item.hidden)
		ImGui::TextWrapped("%s", Tr("Hidden from the library until you restore it."));

	ImGui::Spacing();

	DrawEntryActions(*entry, localCharacters);
	ImGui::Spacing();

	if (entry->chara < 0)
		ImGui::TextDisabled("%s", Tr("This character is not in your game."));
	else if (!m_thumbnails.DrawSheet(entry->chara, entry->colours.data(), ImGui::GetContentRegionAvail().x))
		ImGui::TextDisabled("%s", Tr("Reading the picture..."));

	ImGui::EndChild();
}

void OnlinePalettesView::DrawEntryActions(const Entry& entry,
	const std::vector<PaletteCatalog::Character>& localCharacters)
{
	ImGui::BeginDisabled(m_job.IsBusy() || entry.chara < 0);

	const bool downloaded = m_downloaded.count(entry.item.id) != 0;

	if (ImGui::Button(downloaded ? TrLabel("Download again") : TrLabel("Download")))
		StartDownload(entry);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Saves this palette to your palettes, ready to use in a match."));

	ImGui::SameLine();
	ImGui::BeginDisabled(m_job.IsBusy() || !CanReport(entry));

	if (ImGui::Button(TrLabel("Report")))
		ImGui::OpenPopup(kReportPopup);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Reports an offensive or copied palette. After a few reports, it is hidden until reviewed."));

	DrawConfirm(kReportPopup, Tr("Report this palette as offensive or copied?"), TrLabel("Report"), Task::Report);

	if (m_listing == Listing::Reported)
	{
		ImGui::SameLine();
		ImGui::BeginDisabled(m_job.IsBusy());

		if (ImGui::Button(TrLabel("Restore")))
			StartRestore(entry);

		ImGui::EndDisabled();

		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("%s", Tr("Shows this palette in the library again and clears its reports."));
	}

	if (!entry.item.packId.empty() && !m_packOpen)
	{
		ImGui::SameLine();
		ImGui::BeginDisabled(m_job.IsBusy());

		if (ImGui::Button(TrLabel("Open pack")))
		{
			m_listing = Listing::Packs;
			m_packListPage = 0;
			StartOpenPack(entry.item.packId);
		}

		ImGui::EndDisabled();
	}

	if (!IsMine(entry.item.authorId) && !m_admin)
		return;

	ImGui::SameLine();
	ImGui::BeginDisabled(m_job.IsBusy() || entry.chara < 0);

	if (ImGui::Button(TrLabel("Update...")))
	{
		m_updateFile.clear();
		m_updateTitle.clear();
		m_credit.Prefill({ entry.item.credit });
		ImGui::OpenPopup(kUpdatePopup);
	}

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Replaces this online palette with one from your palettes, keeping its downloads."));

	DrawUpdatePopup(entry, localCharacters);

	ImGui::SameLine();
	ImGui::BeginDisabled(m_job.IsBusy());

	if (ImGui::Button(TrLabel("Delete")))
		ImGui::OpenPopup(kRemovePopup);

	ImGui::EndDisabled();
	DrawConfirm(kRemovePopup, Tr("Delete this palette from the online library?"), TrLabel("Delete"), Task::Remove);
}

void OnlinePalettesView::DrawUpdatePopup(const Entry& entry,
	const std::vector<PaletteCatalog::Character>& localCharacters)
{
	const std::string title = std::string(Tr("Update palette")) + kUpdatePopup;

	ImGui::SetNextWindowSize(ImVec2(Ui::Scaled(kUpdatePopupWidth), 0.0f), ImGuiCond_Appearing);

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	const PaletteCatalog::Character* localChara = nullptr;

	for (const PaletteCatalog::Character& candidate : localCharacters)
	{
		if (candidate.chara == entry.chara)
		{
			localChara = &candidate;
			break;
		}
	}

	ImGui::TextWrapped("%s", TrFormat("Pick a local %s palette to replace \"%s\".", entry.item.chara.c_str(),
		entry.item.name.c_str()).c_str());
	ImGui::Spacing();

	if (localChara == nullptr || localChara->palettes.empty())
	{
		ImGui::TextDisabled("%s", Tr("You have no local palettes for this character."));
	}
	else
	{
		if (m_updateFile.empty())
		{
			const PaletteCatalog::Palette* initial = &localChara->palettes.front();

			for (const PaletteCatalog::Palette& palette : localChara->palettes)
			{
				if (_stricmp(palette.title.c_str(), entry.item.name.c_str()) == 0)
				{
					initial = &palette;
					break;
				}
			}

			m_updateFile = initial->file;
			m_updateTitle = initial->title;
		}

		if (ImGui::BeginChild("##updatechoices", ImVec2(0.0f, Ui::Scaled(kUpdateGridHeight)), ImGuiChildFlags_Borders))
		{
			const ImVec2 cell = PaletteCardFace::CellSize();
			const int columns = ColumnsFor(cell);
			ImDrawList* const draw = ImGui::GetWindowDrawList();

			for (int index = 0; index < static_cast<int>(localChara->palettes.size()); ++index)
			{
				const PaletteCatalog::Palette& palette = localChara->palettes[index];

				if (!StartsNewRow(index, columns))
					ImGui::SameLine();

				ImGui::PushID(index);
				const ImVec2 corner = ImGui::GetCursorScreenPos();

				if (ImGui::InvisibleButton("local", cell))
				{
					m_updateFile = palette.file;
					m_updateTitle = palette.title;
				}

				const bool hovered = ImGui::IsItemHovered();
				const bool picked = _stricmp(m_updateFile.c_str(), palette.file.c_str()) == 0;

				PaletteCardFace::Draw(draw, m_thumbnails, localChara->chara, palette.colours.data(),
					palette.title.c_str(), corner, cell, HighlightOf(picked, hovered));

				ImGui::PopID();
			}
		}

		ImGui::EndChild();
	}

	ImGui::Spacing();
	m_credit.Draw();
	ImGui::Spacing();
	ImGui::BeginDisabled(m_updateFile.empty());

	if (ImGui::Button(TrLabel("Update")))
	{
		StartUpdate(entry, { m_updateFile, m_updateTitle });
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void OnlinePalettesView::DrawPublishPopup()
{
	const std::string title = std::string(Tr("Publish online")) + kPublishPopup;

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	const int count = static_cast<int>(m_publishPalettes.size());

	if (count == 1)
		ImGui::TextUnformatted(m_publishPalettes.front().title.c_str());
	else
		ImGui::TextUnformatted(TrFormat("%d palettes selected", count).c_str());

	ImGui::Spacing();
	m_credit.Draw();
	ImGui::Spacing();

	if (ImGui::Button(TrLabel("Publish")))
	{
		StartPublish(m_publishChara, m_publishPalettes);
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void OnlinePalettesView::DrawConfirm(const char* popup, const char* question, const char* confirmLabel, Task task)
{
	if (!ImGui::BeginPopup(popup))
		return;

	ImGui::TextUnformatted(question);

	if (ImGui::Button(confirmLabel))
	{
		StartConfirmed(task);
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void OnlinePalettesView::DrawPublishButton(int chara, const std::vector<LocalPalette>& palettes)
{
	TakeOutcome();

	if (!m_quotaAsked && !m_job.IsBusy())
		StartQuota();

	const int count = static_cast<int>(palettes.size());
	const std::string label = count > 1 ? TrFormat("Publish %d palettes online", count) : std::string(TrLabel("Publish online"));

	ImGui::BeginDisabled(m_job.IsBusy() || count == 0);

	if (ImGui::Button(label.c_str()))
	{
		m_publishChara = chara;
		m_publishPalettes = palettes;
		m_credit.Prefill(AuthorsOf(palettes));
		ImGui::OpenPopup(kPublishPopup);
	}

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
	{
		ImGui::SetTooltip("%s", count > 1
			? Tr("Shares each selected palette in the Online tab. To keep them together, use Publish a pack.")
			: Tr("Shares this palette in the Online tab so other players can download it."));
	}

	DrawPublishPopup();

	const std::string quota = PaletteHubMessages::QuotaText();

	if (!quota.empty())
		ImGui::TextDisabled("%s", quota.c_str());

	if (m_lastTask == Task::Publish)
		DrawStatus();
}
