#include "Overlay/Panels/ModsPanel.h"

#include "Core/ShellOpen.h"
#include "Core/Text/Language.h"
#include "Core/Text/TextList.h"
#include "Game/Files/ModFiles.h"
#include "Game/Files/ModPacks.h"
#include "Overlay/Framework/DropRouter.h"
#include "Overlay/Panels/RestartPrompt.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace {

constexpr const char* kDropConsumer = "mods";
constexpr int kDropPriority = 10;
constexpr float kListShare = 0.48f;
constexpr float kMinListHeight = 160.0f;
constexpr float kRowCoverWidth = 72.0f;
constexpr float kRowCoverHeight = 48.0f;
constexpr float kMinTextWidth = 120.0f;
constexpr float kSearchWidth = 200.0f;
constexpr float kFooterLines = 4.0f;
constexpr const char* kZipFilter = "A mod (*.zip)\0*.zip\0All files\0*.*\0";
constexpr const char* kRowPayload = "UNI2_MOD_ROW";
constexpr const char* kRemovePopup = "##removemodfrommenu";
constexpr int kNoIndex = -1;

const ImVec4 kUserText(0.45f, 0.90f, 0.50f, 1.0f);
const ImVec4 kGameplayColour(0.95f, 0.70f, 0.35f, 1.0f);
const ImVec4 kProblemColour(0.95f, 0.55f, 0.45f, 1.0f);

void HoverTip(const char* text)
{
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", Tr(text));
}

ImVec2 RowCover()
{
	return Ui::Scaled(kRowCoverWidth, kRowCoverHeight);
}

bool DrawRowSwitch(float rowHeight, bool& value)
{
	const float offset = (std::max)(0.0f, (rowHeight - ImGui::GetFrameHeight()) * 0.5f);

	ImGui::BeginGroup();

	if (offset > 0.0f)
		ImGui::Dummy(ImVec2(0.0f, offset));

	const bool changed = ImGui::Checkbox("##on", &value);
	ImGui::EndGroup();
	return changed;
}

}

void ModsPanel::Draw()
{
	EnsureDropConsumer();
	DropRouter::SetActive(kDropConsumer, true);
	m_art.BeginFrame();
	TakeInstalls();

	if (!ImGui::BeginTabBar("##modstabs"))
		return;

	if (ImGui::BeginTabItem(TrLabel("Mods")))
	{
		DrawTools();
		DrawListTools();

		const ImVec2 room = ImGui::GetContentRegionAvail();
		const float height = (std::max)(room.y - ImGui::GetFrameHeightWithSpacing() * kFooterLines,
			Ui::Scaled(kMinListHeight));

		DrawList(ImVec2(room.x * kListShare, height));
		ImGui::SameLine();

		if (ImGui::BeginChild("##moddetailpane", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
			DrawDetails();

		ImGui::EndChild();

		DrawRemovePopup();
		ApplyMove();
		DrawFooter();
		ImGui::EndTabItem();
	}

	if (ImGui::BeginTabItem(TrLabel("Help")))
	{
		DrawHelp();
		ImGui::EndTabItem();
	}

	ImGui::EndTabBar();

	if (!m_dirty)
		return;

	m_dirty = false;
	ModFiles::Rescan();
}

void ModsPanel::OnClosed()
{
	DropRouter::SetActive(kDropConsumer, false);
	m_art.Release();
	m_details.Release();
	m_addonDetails.Release();
}

void ModsPanel::TakeInstalls()
{
	std::string picked;

	if (m_zipDialog.TakeResult(picked) && !picked.empty())
		Install(picked);

	if (m_folderDialog.TakeResult(picked) && !picked.empty())
		Install(picked);

	ProcessQueue();
}

void ModsPanel::EnsureDropConsumer()
{
	if (m_dropRegistered)
		return;

	m_dropRegistered = true;
	DropRouter::Register({ kDropConsumer, { "zip" }, true, kDropPriority },
		[this](const std::vector<std::string>& paths)
		{
			for (const std::string& path : paths)
				Install(path);
		});
}

void ModsPanel::Install(const std::string& source)
{
	m_queue.push_back(source);
	m_changed = true;
}

void ModsPanel::ProcessQueue()
{
	if (m_queue.empty() || ModPacks::IsInstalling())
		return;

	ModPacks::BeginInstall(m_queue.front());
	m_queue.erase(m_queue.begin());
}

void ModsPanel::DrawTools()
{
	if (ImGui::Button(TrLabel("Install a zip...")) && !m_zipDialog.IsRunning())
		m_zipDialog.BeginOpen(Tr("Choose a mod"), kZipFilter);

	HoverTip("You can also drop a zip or a folder on the game window.");
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Install a folder...")) && !m_folderDialog.IsRunning())
		m_folderDialog.BeginFolder(Tr("Choose a mod's folder"));

	HoverTip("Copies the folder into your mods. The original stays where it is.");
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Open the folder")))
		ShellOpen::Open(ModPacks::Root());

	ImGui::SameLine();
	ImGui::BeginDisabled(ModPacks::IsScanning());

	if (ImGui::Button(TrLabel("Rescan")))
		ModPacks::RequestScan();

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Sort by rules")))
	{
		if (ModPacks::SortByRules())
			MarkChanged();
		else
			snprintf(m_status, sizeof(m_status), "%s", Tr("The mods' rules contradict each other, so nothing was moved."));
	}

	HoverTip("Moves each mod to where its mod.ini asks to be.");

	if (m_profiles.Draw())
		MarkChanged();

	if (ModPacks::IsInstalling() || !m_queue.empty())
		UiText::Muted("%s", ModPacks::InstallStatus().c_str());
	else if (ModPacks::IsScanning())
		UiText::Muted("Looking for changes in the mods folder...");
	else if (m_status[0] != '\0')
		UiText::Muted("%s", m_status);
}

void ModsPanel::DrawListTools()
{
	Ui::SetItemWidth(kSearchWidth);

	if (ImGui::InputTextWithHint("##modsearch", Tr("Search"), m_search.InputBuf, IM_ARRAYSIZE(m_search.InputBuf)))
		m_search.Build();

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("All on")))
	{
		ModPacks::SetAllEnabled(true);
		MarkChanged();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("All off")))
	{
		ModPacks::SetAllEnabled(false);
		MarkChanged();
	}
}

void ModsPanel::DrawList(const ImVec2& size)
{
	if (ImGui::BeginChild("##modlist", size, ImGuiChildFlags_Borders))
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float inner = ImGui::GetContentRegionAvail().x;
		const float used = ImGui::GetFrameHeight() + RowCover().x + style.ItemSpacing.x * 2.0f;
		const float textWidth = (std::max)(Ui::Scaled(kMinTextWidth), inner - used);

		DrawUserRow(textWidth);

		for (int i = 0; i < ModPacks::Count(); ++i)
			DrawRow(i, textWidth);

		DrawAddons(textWidth);
	}

	ImGui::EndChild();
}

void ModsPanel::DrawUserRow(float textWidth)
{
	const ImVec2 cover = RowCover();

	ImGui::PushID("##userfiles");

	if (ListRow::Begin(false, cover.y))
		ShellOpen::Open(ModFiles::Root());

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", ModFiles::Root());

	if (ImGui::BeginPopup(ListRow::kMenu))
	{
		if (ImGui::MenuItem(TrLabel("Open its folder")))
			ShellOpen::Open(ModFiles::Root());

		ImGui::EndPopup();
	}

	m_art.DrawPlaceholder(Tr("Your files"), cover);
	ImGui::SameLine();

	ImGui::BeginGroup();
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWidth);
	ImGui::TextColored(kUserText, "%s", Tr("Your files"));
	ImGui::PopTextWrapPos();
	ImGui::TextDisabled("%s", TrFormat("%d file(s) - always on, always first", ModFiles::UserFileCount()).c_str());
	ImGui::EndGroup();

	ImGui::PopID();
}

void ModsPanel::DrawRow(int index, float textWidth)
{
	const ModPacks::Pack* const pack = ModPacks::At(index);

	if (pack == nullptr || !Matches(*pack))
		return;

	const ImVec2 cover = RowCover();
	const bool selected = m_pick == Pick::Mod && TextList::SameNoCase(m_selected, pack->id);

	ImGui::PushID(index);

	if (ListRow::Begin(selected, cover.y))
	{
		m_pick = Pick::Mod;
		m_selected = pack->id;
	}

	DrawDragAndDrop(index, *pack);
	DrawRowMenu(index, *pack);

	bool enabled = pack->enabled;

	if (DrawRowSwitch(cover.y, enabled))
	{
		const int extra = ModPacks::SetEnabled(index, enabled);

		if (extra > 0)
			snprintf(m_status, sizeof(m_status), "%s", TrFormat("%d mod(s) it needs were turned on too.", extra).c_str());

		MarkChanged();
	}

	ImGui::SameLine();
	m_art.DrawFile(pack->preview, pack->manifest.name, cover);
	ImGui::SameLine();

	ImGui::BeginGroup();

	if (!pack->enabled)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWidth);
	ImGui::TextUnformatted(pack->manifest.name.c_str());
	ImGui::PopTextWrapPos();

	if (!pack->enabled)
		ImGui::PopStyleColor();

	ImGui::TextDisabled("%s", TrFormat("%d file(s)", pack->files).c_str());
	DrawRowBadges(*pack);
	ImGui::EndGroup();

	ImGui::PopID();
}

void ModsPanel::DrawRowBadges(const ModPacks::Pack& pack)
{
	if (pack.gameplayFiles > 0)
	{
		ImGui::SameLine();
		ImGui::TextColored(kGameplayColour, "%s", Tr("gameplay"));
		HoverTip("Changes gameplay. Online, the other player needs it too.");
	}

	if (!pack.issues.empty() || !pack.wrapper.empty())
	{
		ImGui::SameLine();
		ImGui::TextColored(kProblemColour, "(!)");
		HoverTip("Needs attention. Select it to see why.");
	}

	if (pack.beaten > 0)
	{
		ImGui::SameLine();
		ImGui::TextDisabled("%s", Tr("partly replaced"));

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", TrFormat("%d file(s) are used from %s instead.", pack.beaten,
				pack.beatenBy.c_str()).c_str());
		}
	}
}

void ModsPanel::DrawRowMenu(int index, const ModPacks::Pack& pack)
{
	if (!ImGui::BeginPopup(ListRow::kMenu))
		return;

	const int last = ModPacks::Count() - 1;
	int to = kNoIndex;

	if (ImGui::MenuItem(TrLabel("Move to the top"), nullptr, false, index > 0))
		to = 0;

	if (ImGui::MenuItem(TrLabel("Move up"), nullptr, false, index > 0))
		to = index - 1;

	if (ImGui::MenuItem(TrLabel("Move down"), nullptr, false, index < last))
		to = index + 1;

	if (ImGui::MenuItem(TrLabel("Move to the bottom"), nullptr, false, index < last))
		to = last;

	if (to != kNoIndex)
	{
		m_moveFrom = index;
		m_moveTo = to;
	}

	ImGui::Separator();

	if (ImGui::MenuItem(TrLabel("Only this mod on")))
	{
		ModPacks::SetAllEnabled(false);
		ModPacks::SetEnabled(index, true);
		MarkChanged();
	}

	if (ImGui::MenuItem(TrLabel("Open its folder")))
		ShellOpen::Open(pack.path);

	ImGui::Separator();

	if (ImGui::MenuItem(TrLabel("Move to the Recycle Bin...")))
	{
		m_removeId = pack.id;
		m_removeName = pack.manifest.name;
		m_openRemove = true;
	}

	ImGui::EndPopup();
}

void ModsPanel::DrawAddons(float textWidth)
{
	const std::vector<AddonManager::Record>& addons = AddonManager::All();

	if (addons.empty())
		return;

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Add-ons"));

	for (int i = 0; i < static_cast<int>(addons.size()); ++i)
		DrawAddonRow(i, addons[i], textWidth);
}

void ModsPanel::DrawAddonRow(int index, const AddonManager::Record& record, float textWidth)
{
	if (!MatchesAddon(record))
		return;

	const ImVec2 cover = RowCover();
	const bool selected = m_pick == Pick::Addon && TextList::SameNoCase(m_selected, record.manifest.id);

	ImGui::PushID(100000 + index);

	if (ListRow::Begin(selected, cover.y))
	{
		m_pick = Pick::Addon;
		m_selected = record.manifest.id;
	}

	DrawAddonMenu(record);

	bool enabled = record.enabled;

	if (DrawRowSwitch(cover.y, enabled))
		AddonManager::SetEnabled(record.manifest.id, enabled);

	ImGui::SameLine();
	m_art.DrawFile(record.preview, record.manifest.name, cover);
	ImGui::SameLine();

	ImGui::BeginGroup();

	if (!record.enabled)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textWidth);
	ImGui::TextUnformatted(record.manifest.name.c_str());
	ImGui::PopTextWrapPos();

	if (!record.enabled)
		ImGui::PopStyleColor();

	const char* const state = !record.error.empty() ? Tr("error")
		: !record.enabled ? Tr("off")
		: record.loaded ? Tr("loaded")
		: Tr("on");

	if (!record.manifest.version.empty())
		ImGui::TextDisabled("%s - %s", record.manifest.version.c_str(), state);
	else
		ImGui::TextDisabled("%s", state);

	if (!record.error.empty())
	{
		ImGui::SameLine();
		ImGui::TextColored(kProblemColour, "(!)");
		HoverTip("Needs attention. Select it to see why.");
	}

	ImGui::EndGroup();
	ImGui::PopID();
}

void ModsPanel::DrawAddonMenu(const AddonManager::Record& record)
{
	if (!ImGui::BeginPopup(ListRow::kMenu))
		return;

	if (ImGui::MenuItem(record.enabled ? TrLabel("Turn off") : TrLabel("Turn on")))
		AddonManager::SetEnabled(record.manifest.id, !record.enabled);

	if (ImGui::MenuItem(TrLabel("Reload Lua"), nullptr, false, record.manifest.IsLua()))
		AddonManager::ReloadLua();

	if (ImGui::MenuItem(TrLabel("Open its folder")))
		ShellOpen::Open(record.folder);

	ImGui::EndPopup();
}

void ModsPanel::DrawDragAndDrop(int index, const ModPacks::Pack& pack)
{
	if (ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload(kRowPayload, &index, sizeof(index));
		ImGui::TextUnformatted(pack.manifest.name.c_str());
		ImGui::EndDragDropSource();
	}

	if (!ImGui::BeginDragDropTarget())
		return;

	if (const ImGuiPayload* const payload = ImGui::AcceptDragDropPayload(kRowPayload))
	{
		m_moveFrom = *static_cast<const int*>(payload->Data);
		m_moveTo = index;
	}

	ImGui::EndDragDropTarget();
}

void ModsPanel::DrawRemovePopup()
{
	if (m_openRemove)
	{
		m_openRemove = false;
		ImGui::OpenPopup(kRemovePopup);
	}

	if (!ImGui::BeginPopup(kRemovePopup))
		return;

	ImGui::TextUnformatted(TrFormat("Move %s to the Recycle Bin?", m_removeName.c_str()).c_str());

	if (ImGui::Button(TrLabel("Yes, remove it")))
	{
		const int index = IndexOfId(m_removeId);

		if (index != kNoIndex && ModPacks::Uninstall(index, m_status, sizeof(m_status)))
			MarkChanged();

		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void ModsPanel::ApplyMove()
{
	if (m_moveFrom != kNoIndex && m_moveTo != kNoIndex && ModPacks::MoveTo(m_moveFrom, m_moveTo))
		MarkChanged();

	m_moveFrom = kNoIndex;
	m_moveTo = kNoIndex;
}

void ModsPanel::DrawDetails()
{
	if (m_pick == Pick::Addon)
	{
		const AddonManager::Record* const record = AddonManager::Find(m_selected);

		if (record != nullptr)
		{
			m_addonDetails.Draw(*record);
			return;
		}

		UiText::Muted("Pick a mod or add-on in the list to see its details.");
		return;
	}

	if (m_details.Draw(SelectedIndex(), m_status, sizeof(m_status)))
		MarkChanged();
}

void ModsPanel::DrawFooter()
{
	if (ModPacks::Count() == 0 && AddonManager::Count() == 0)
	{
		UiText::Muted("No mods installed. Install a zip, or drop a mod's folder into %s.",
			ModPacks::Root().c_str());
		return;
	}

	if (ModPacks::Count() > 0)
		UiText::Good("%d file(s) from %d mod(s) are in use.", ModPacks::FileCount(), ModPacks::EnabledCount());

	if (ModPacks::IssueCount() > 0)
		UiText::Warn("%d problem(s) need attention. The mods marked (!) say why.", ModPacks::IssueCount());

	if (!m_changed && !AddonManager::NeedsRestart())
		return;

	RestartPrompt::Draw("The music, the stage list and some sound effects are only read when the "
		"game starts. Restart to use every file of the mods you changed.");
}

void ModsPanel::DrawHelp()
{
	ImGui::TextWrapped("%s", Tr("A mod is a folder that uses UNI2's file paths. For example, a mod "
		"that replaces Hyde's voice only holds se\\battle_se\\chr000. Install a zip or drop the "
		"folder in yourself. It shows up in the list within a second, with no restart."));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("While this window is open you can also drop zips and folders on the game "
		"window to install them."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Turning a mod off"));

	ImGui::TextWrapped("%s", Tr("The game uses its original file again the next time it loads it, on the next "
		"match or screen. Nothing is copied over the game and the d archive is never touched, so "
		"removing every mod leaves your install exactly as Steam put it."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("When two mods change the same file"));

	ImGui::TextWrapped("%s", Tr("The mod higher in the list wins that file only. The rest of the lower mod "
		"still applies. Drag a mod up or down, or right-click it, to choose which one wins. The Conflicts "
		"tab of a mod lists every shared file and which mod wins it."));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("Files are looked up in this order:"));
	ImGui::BulletText("%s", Tr("a loaded game patch"));
	ImGui::BulletText("%s", Tr("Your files (the top row, the Mods folder)"));
	ImGui::BulletText("%s", Tr("this list, top to bottom"));
	ImGui::BulletText("%s", Tr("UNI2's d archive, for everything else"));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Profiles"));

	ImGui::TextWrapped("%s", Tr("A profile saves which mods are on and their order. Pick one to switch the "
		"whole list at once. A * after its name means the list changed since it was saved."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Stages are different"));

	ImGui::TextWrapped("%s", Tr("The game reads its stage list only when it starts, so a stage from a mod "
		"appears after a restart. Every bg\\bgNNN folder with a bg.fbx.bin is added, with the values "
		"from its stage.txt. If two mods use the same number, the higher one is used."));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("A folder with only a model to convert gets an Install as a stage button "
		"instead."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Music"));

	ImGui::TextWrapped("%s", Tr("Every mod's Bgm\\bgm.txt is added to the game's music list, with yours, after "
		"a restart. If two mods use the same slot, the higher one keeps it and the other track moves "
		"to a free slot, so both can be played. The mod's grpdat\\CSel\\bgmselect.txt follows the move."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Making a mod"));

	ImGui::TextWrapped("%s", Tr("Put your files at the same paths the game uses, and add a mod.ini to give "
		"it a name. A folder without one still works and is listed by its folder name."));

	ImGui::Spacing();
	ImGui::TextUnformatted(Tr("[Mod]\nName = Hyde speaks UNI\nAuthor = you\nVersion = 1.0\n"
		"Note = His UNI[st] voice, all 96 lines."));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("Optional keys in [Mod]:"));
	ImGui::BulletText("%s", Tr("Url: the mod's web page"));
	ImGui::BulletText("%s", Tr("Category: one word to group it, like Voices"));
	ImGui::BulletText("%s", Tr("Requires: mods it needs, by folder name or Id"));
	ImGui::BulletText("%s", Tr("Conflicts: mods it does not work with"));
	ImGui::BulletText("%s", Tr("Above and Below: mods it must sit above or below"));
	ImGui::BulletText("%s", Tr("Id: the name other mods use for it. Default: the folder name"));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("A stage can have a section, named after its folder, to set its name "
		"and its picture in your mod's stage select sheet:"));

	ImGui::Spacing();
	ImGui::TextUnformatted(Tr("[bg068]\nName = Garden at Night\nCard = 30"));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("To share a mod, send the folder. Your switches and order stay in your "
		"ini."));

	ImGui::Spacing();
	ImGui::SeparatorText(Tr("Online"));

	ImGui::TextWrapped("%s", Tr("Mods stay loaded when you play online. Art and sound only change what you "
		"see, but a mod with data or script files changes gameplay and will desync with the other "
		"player."));

	ImGui::Spacing();
	ImGui::TextWrapped("%s", Tr("Mods with such files are marked gameplay in the list."));
}

bool ModsPanel::Matches(const ModPacks::Pack& pack) const
{
	if (!m_search.IsActive())
		return true;

	const ModManifest& manifest = pack.manifest;

	return m_search.PassFilter(manifest.name.c_str()) || m_search.PassFilter(manifest.author.c_str()) ||
		m_search.PassFilter(manifest.category.c_str()) || m_search.PassFilter(pack.id.c_str());
}

bool ModsPanel::MatchesAddon(const AddonManager::Record& record) const
{
	if (!m_search.IsActive())
		return true;

	const AddonManifest& manifest = record.manifest;

	return m_search.PassFilter(manifest.name.c_str()) || m_search.PassFilter(manifest.author.c_str()) ||
		m_search.PassFilter(manifest.id.c_str());
}

int ModsPanel::SelectedIndex() const
{
	if (m_pick != Pick::Mod)
		return kNoIndex;

	return IndexOfId(m_selected);
}

int ModsPanel::IndexOfId(const std::string& id) const
{
	for (int i = 0; i < ModPacks::Count(); ++i)
	{
		if (TextList::SameNoCase(ModPacks::At(i)->id, id))
			return i;
	}

	return kNoIndex;
}

void ModsPanel::MarkChanged()
{
	m_dirty = true;
	m_changed = true;
}
