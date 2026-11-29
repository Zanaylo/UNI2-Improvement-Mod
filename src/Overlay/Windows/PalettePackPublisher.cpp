#include "Overlay/Windows/PalettePackPublisher.h"

#include "Core/FileSystem.h"
#include "Core/Text/Language.h"
#include "Core/logger.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Windows/PaletteHubMessages.h"
#include "Palette/PaletteFile.h"
#include "Palette/PaletteLibrary.h"
#include "Palette/PaletteManager.h"

#include <Windows.h>

#include <utility>

namespace {

constexpr const char* kPopup = "###publishpack";
constexpr float kListHeight = 220.0f;
constexpr float kFormWidth = 420.0f;
constexpr float kFieldWidth = 400.0f;

std::vector<uint8_t> ReadIfPresent(const std::string& path)
{
	std::vector<uint8_t> bytes;

	if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
		ReadWholeFile(path, bytes);

	return bytes;
}

}

PalettePackPublisher::PalettePackPublisher()
	: m_job("palette pack")
{
}

void PalettePackPublisher::Release()
{
	if (m_job.IsBusy())
		return;

	m_job.Abandon();
	m_hasResult = false;
	m_startError.clear();
}

int PalettePackPublisher::SelectedCount(const std::vector<PaletteCatalog::Character>& characters) const
{
	int count = 0;

	for (const PaletteCatalog::Character& character : characters)
	{
		if (m_excluded.count(character.chara) == 0)
			count += static_cast<int>(character.palettes.size());
	}

	return count;
}

std::vector<PalettePackPublisher::Source> PalettePackPublisher::SelectedSources(
	const std::vector<PaletteCatalog::Character>& characters) const
{
	std::vector<Source> sources;

	for (const PaletteCatalog::Character& character : characters)
	{
		if (m_excluded.count(character.chara) != 0)
			continue;

		const std::string chara = PaletteManager::GetCharaName(character.chara);

		for (const PaletteCatalog::Palette& palette : character.palettes)
		{
			sources.push_back({ chara, palette.title, PaletteLibrary::PathOf(character.chara, palette.file.c_str()),
				PaletteLibrary::PathOf(character.chara, PaletteFile::CompanionOf(palette.file).c_str()) });
		}
	}

	return sources;
}

void PalettePackPublisher::StartPublish(const std::vector<PaletteCatalog::Character>& characters)
{
	const std::vector<Source> sources = SelectedSources(characters);
	const std::string name = m_name;
	const std::string description = m_description;

	m_hasResult = false;
	m_startError.clear();

	const Job::Start start = m_job.Run(PaletteHubSignIn::Required, [sources, name, description](
		const PaletteHubClient& client, const std::string& token, Outcome& outcome, PaletteHubProgress& progress)
	{
		outcome.total = static_cast<int>(sources.size());
		progress.total = outcome.total;

		PaletteHubProtocol::Pack pack;

		if (!client.CreatePack(token, name, description, pack, outcome.error))
			return;

		for (const auto& [first, end] : PaletteHubProtocol::Batches(sources.size()))
		{
			if (progress.cancel)
			{
				outcome.cancelled = true;
				break;
			}

			std::vector<PaletteHubProtocol::Upload> uploads;

			for (size_t i = first; i < end; ++i)
			{
				PaletteHubProtocol::Upload upload{ sources[i].chara, sources[i].title, {}, ReadIfPresent(sources[i].companionPath) };

				if (ReadWholeFile(sources[i].path, upload.file))
					uploads.push_back(std::move(upload));
				else
					++outcome.skipped;
			}

			PaletteHubProtocol::AddResult result;

			if (!uploads.empty() && !client.AddToPack(token, pack.id, uploads, result, outcome.error))
				return;

			outcome.added += result.added;
			outcome.skipped += result.skipped;
			outcome.sent = static_cast<int>(end);
			progress.done = outcome.sent;
		}

		LOG("palette hub: pack %s got %llu palette(s), %llu skipped", pack.id.c_str(),
			static_cast<unsigned long long>(outcome.added), static_cast<unsigned long long>(outcome.skipped));
		outcome.ok = true;
		PaletteHubSession::RefreshQuota(client, token);
	});

	if (start == Job::Start::NoSteam)
		m_startError = PaletteHubMessages::NoSteam();
}

void PalettePackPublisher::TakeOutcome()
{
	Outcome outcome;

	if (!m_job.Take(outcome))
		return;

	if (outcome.error.code == PaletteHubMessages::kUnauthorized)
		PaletteHubSession::Forget();

	m_result = std::move(outcome);
	m_hasResult = true;
}

void PalettePackPublisher::DrawButton(const std::vector<PaletteCatalog::Character>& characters)
{
	TakeOutcome();

	ImGui::BeginDisabled(characters.empty());

	if (ImGui::Button(TrLabel("Publish a pack...")))
	{
		if (!m_job.IsBusy())
			m_hasResult = false;

		ImGui::OpenPopup(kPopup);
	}

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr("Shares many of your palettes at once, grouped as one pack in the Online tab."));

	DrawPopup(characters);
}

void PalettePackPublisher::DrawPopup(const std::vector<PaletteCatalog::Character>& characters)
{
	const std::string title = std::string(Tr("Publish a pack")) + kPopup;

	ImGui::SetNextWindowSize(ImVec2(Ui::Scaled(kFormWidth), 0.0f), ImGuiCond_Appearing);

	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	if (m_job.IsBusy())
		DrawProgress();
	else if (m_hasResult)
		DrawResult();
	else
		DrawForm(characters);

	ImGui::EndPopup();
}

void PalettePackPublisher::DrawForm(const std::vector<PaletteCatalog::Character>& characters)
{
	ImGui::TextUnformatted(Tr("Pack name"));
	Ui::SetItemWidth(kFieldWidth);
	ImGui::InputText("##packname", m_name, sizeof(m_name));

	ImGui::TextUnformatted(Tr("Description"));
	Ui::SetItemWidth(kFieldWidth);
	ImGui::InputText("##packdescription", m_description, sizeof(m_description));

	ImGui::Spacing();
	DrawCharacterList(characters);

	const int count = SelectedCount(characters);
	const bool tooMany = count > static_cast<int>(PaletteHubProtocol::kMaxPackPalettes);

	if (tooMany)
		UiText::Warn("%s", Tr("A pack holds up to 500 palettes. Pick fewer characters."));
	else
		ImGui::TextDisabled("%s", TrFormat("%d palette(s) will be published.", count).c_str());

	const std::string quota = PaletteHubMessages::QuotaText();

	if (!quota.empty())
		ImGui::TextDisabled("%s", quota.c_str());

	if (!m_startError.empty())
		UiText::Warn("%s", m_startError.c_str());

	ImGui::Spacing();
	ImGui::BeginDisabled(m_name[0] == '\0' || count == 0 || tooMany);

	if (ImGui::Button(TrLabel("Publish")))
		StartPublish(characters);

	ImGui::EndDisabled();

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && m_name[0] == '\0')
		ImGui::SetTooltip("%s", Tr("Give the pack a name first."));

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();
}

void PalettePackPublisher::DrawCharacterList(const std::vector<PaletteCatalog::Character>& characters)
{
	ImGui::TextUnformatted(Tr("Characters"));
	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Select all")))
		m_excluded.clear();

	ImGui::SameLine();

	if (ImGui::SmallButton(TrLabel("Select none")))
	{
		for (const PaletteCatalog::Character& character : characters)
			m_excluded.insert(character.chara);
	}

	if (!ImGui::BeginChild("##packcharacters", ImVec2(0.0f, Ui::Scaled(kListHeight)), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	for (const PaletteCatalog::Character& character : characters)
	{
		bool included = m_excluded.count(character.chara) == 0;
		const std::string label = character.name + " (" + std::to_string(character.palettes.size()) + ")";

		ImGui::PushID(character.chara);

		if (ImGui::Checkbox(label.c_str(), &included))
		{
			if (included)
				m_excluded.erase(character.chara);
			else
				m_excluded.insert(character.chara);
		}

		ImGui::PopID();
	}

	ImGui::EndChild();
}

void PalettePackPublisher::DrawProgress()
{
	const PaletteHubProgress& progress = m_job.Progress();
	const int total = progress.total.load();
	const int done = progress.done.load();
	const float fraction = total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.0f;

	ImGui::TextUnformatted(TrFormat("Publishing %d of %d...", done, total).c_str());
	ImGui::ProgressBar(fraction, ImVec2(Ui::Scaled(kFieldWidth), 0.0f));

	ImGui::BeginDisabled(progress.cancel.load());

	if (ImGui::Button(TrLabel("Stop")))
		m_job.RequestCancel();

	ImGui::EndDisabled();
}

std::string PalettePackPublisher::ResultText() const
{
	const int added = static_cast<int>(m_result.added);
	const int skipped = static_cast<int>(m_result.skipped);

	if (!m_result.ok && added == 0)
		return PaletteHubMessages::Describe(m_result.error);

	if (!m_result.ok)
	{
		return TrFormat("Stopped after %d of %d palettes: %s", m_result.sent, m_result.total,
			PaletteHubMessages::Describe(m_result.error));
	}

	if (m_result.cancelled)
		return TrFormat("Stopped. %d palette(s) were published.", added);

	if (skipped > 0)
		return TrFormat("Pack published with %d palette(s). %d were already online or could not be read.", added, skipped);

	return TrFormat("Pack published with %d palette(s).", added);
}

void PalettePackPublisher::DrawResult()
{
	const std::string text = ResultText();

	if (m_result.ok)
		ImGui::TextWrapped("%s", text.c_str());
	else
		UiText::Warn("%s", text.c_str());

	if (ImGui::Button(TrLabel("Close")))
	{
		m_hasResult = false;
		ImGui::CloseCurrentPopup();
	}
}
