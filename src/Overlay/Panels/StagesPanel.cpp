#include "Overlay/Panels/StagesPanel.h"

#include "Game/Stages/BgGrade.h"
#include "Game/Files/FbGameFolder.h"
#include "Game/Stages/BgMipmaps.h"
#include "Game/Files/ModFiles.h"
#include "Game/Stages/StagePlacement.h"
#include "Game/Stages/ExtraStages.h"
#include "Game/Stages/OnlineStage.h"
#include "Game/Lobby/RoomStage.h"
#include "Game/Stages/BgCeiling.h"
#include "Game/Stages/StageImport.h"
#include "Game/Stages/StageLibrary.h"
#include "Game/Stages/StageObjects.h"
#include "Game/Stages/StageReplacements.h"
#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Overlay/Widgets/BoldText.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Overlay/Panels/RestartPrompt.h"
#include "Overlay/Framework/WindowManager.h"
#include "Overlay/Windows/StageFieldsWindow.h"
#include "Core/Text/Language.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr float kListHeight = 220.0f;
constexpr float kNumberColumn = 60.0f;
constexpr float kSizeColumn = 80.0f;
constexpr float kActionColumn = 150.0f;
constexpr float kPortedActionColumn = 275.0f;
constexpr float kCheckboxGap = 24.0f;
constexpr float kPortedHeight = 330.0f;
constexpr float kStepperColumn = 118.0f;
constexpr float kInGameColumn = 70.0f;
constexpr float kPlacementWidth = 260.0f;
constexpr float kMostMove = 40.0f;
constexpr float kMoveSpeed = 0.05f;
constexpr float kFovSpeed = 0.1f;
constexpr float kHorizonSpeed = 0.005f;
constexpr float kMostHorizon = 2.0f;
constexpr float kAngleSpeed = 0.1f;
constexpr float kMostTilt = 90.0f;
constexpr float kMostTurn = 180.0f;

constexpr float kStepPercent = 5.0f;
constexpr float kDragSpeed = 0.5f;
constexpr float kLeastBrightness = 25.0f;
constexpr float kMostBrightness = 300.0f;
constexpr float kMostGlow = 400.0f;
constexpr float kLeastSize = 10.0f;
constexpr float kMostSize = 400.0f;

const ImVec4 kPlayingText(0.45f, 0.90f, 0.50f, 1.0f);
constexpr float kStageSidebarWidth = 340.0f;
constexpr float kStageThumbW = 74.0f;
constexpr float kStageThumbH = 44.0f;
constexpr float kStagePreviewW = 108.0f;
constexpr float kStagePreviewH = 220.0f;
constexpr float kStageRounding = 4.0f;
constexpr ImU32 kStageThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);

bool ContainsNoCase(const std::string& haystack, const char* needle)
{
	if (needle == nullptr || needle[0] == '\0')
		return true;

	const size_t needleLen = strlen(needle);

	if (needleLen > haystack.size())
		return false;

	for (size_t at = 0; at + needleLen <= haystack.size(); ++at)
	{
		if (_strnicmp(haystack.c_str() + at, needle, needleLen) == 0)
			return true;
	}

	return false;
}

bool DrawFilterPill(const char* label, bool active)
{
	if (active)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ModStyle::kAccent);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ModStyle::kAccentBright);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModStyle::kAccent);
		ImGui::PushStyleColor(ImGuiCol_Text, ModStyle::kAccentText);
	}
	else
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ModStyle::kCard);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ModStyle::kCardEdge);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ModStyle::kCardEdge);
		ImGui::PushStyleColor(ImGuiCol_Text, ModStyle::kText);
	}

	const bool clicked = ImGui::Button(label);
	ImGui::PopStyleColor(4);
	return clicked;
}

void DrawThumbFallback(ImDrawList* draw, const ImVec2& corner, const ImVec2& bottomRight, int slot, int key)
{
	char badge[16] = {};

	if (slot >= 0)
		sprintf_s(badge, "#%d", slot);
	else
		sprintf_s(badge, "%d", key);

	const ImVec2 size = ImGui::CalcTextSize(badge);
	draw->AddText(
		ImVec2(corner.x + (bottomRight.x - corner.x - size.x) * 0.5f,
			corner.y + (bottomRight.y - corner.y - size.y) * 0.5f),
		ImGui::GetColorU32(ModStyle::kMuted), badge);
}

void Resize(StagePlacement::Place& place, float size)
{
	const float was = place.scale[0];

	if (was <= 0.0f)
	{
		for (int i = 0; i < 3; ++i)
			place.scale[i] = size;

		return;
	}

	const float by = size / was;

	for (int i = 0; i < 3; ++i)
		place.scale[i] *= by;
}

void HoverTip(const char* text)
{
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", Tr(text));
}

void ShowFields(int id, int slot, const std::string& name)
{
	WindowContainer* const container = WindowManager::GetInstance().GetContainer();
	StageFieldsWindow* const window = container != nullptr
		? container->GetWindow<StageFieldsWindow>(WindowType_StageFields) : nullptr;

	if (window != nullptr)
		window->Show(id, slot, name);
}

void AdvancedButton(int id, int slot, const std::string& name)
{
	if (ImGui::SmallButton(TrLabel("Advanced")))
		ShowFields(id, slot, name);

	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip(Tr("Camera, fog, shadows, bloom and smoothing for this stage."));
}

float Snapped(float percent, float step)
{
	const float moved = floorf((percent + step) / kStepPercent + 0.5f) * kStepPercent;

	return moved < 0.0f ? 0.0f : moved;
}

void Megabytes(uint32_t bytes, char* out, size_t size)
{
	sprintf_s(out, size, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

constexpr int kUnbound = 10000;

struct Listed
{
	int slot;
	int id;
	int key;
	bool shown;
	std::string name;
	std::string from;
	bool yours;
	bool replaced;
};

int FilterName(ImGuiInputTextCallbackData* data)
{
	return StageImport::NameAccepts(data->EventChar) ? 0 : 1;
}

int Order(const Listed& row)
{
	return row.slot >= 0 ? row.slot : kUnbound + row.id;
}

void Gather(std::vector<Listed>& out)
{
	out.clear();

	for (int i = 0; i < ExtraStages::StageCount(); ++i)
	{
		const ExtraStages::Stage* const stage = ExtraStages::StageAt(i);

		if (stage == nullptr || !StageLibrary::IsGameStage(stage->number))
			continue;

		Listed row = {};
		row.slot = stage->number;
		row.id = -1;
		row.key = stage->number;
		row.shown = true;
		row.name = stage->name.empty() ? stage->folder : stage->name;
		row.from = "UNI2, bg\\" + stage->folder;
		row.yours = false;

		std::string replacement;
		row.replaced = StageReplacements::Replaced(stage->number, replacement);

		if (row.replaced)
		{
			char place[160] = {};
			sprintf_s(place, "in place of %s, Mods\\bg\\bg%03d", row.name.c_str(), stage->number);

			row.from = place;
			row.name = replacement.empty() ? row.name : replacement;
		}

		out.push_back(row);
	}

	std::vector<StageLibrary::Entry> library;
	StageLibrary::Snapshot(library);

	for (const StageLibrary::Entry& entry : library)
	{
		if (StageImport::Dropped(entry.id))
			continue;

		char folder[24] = {};
		sprintf_s(folder, ", bg%03d", entry.id);

		Listed row = {};
		row.slot = entry.slot;
		row.id = entry.id;
		row.key = entry.id;
		row.shown = entry.shown;
		row.name = entry.name;
		row.from = entry.game + " " + entry.folder + folder;
		row.yours = true;

		out.push_back(row);
	}

	std::sort(out.begin(), out.end(),
		[](const Listed& a, const Listed& b) { return Order(a) < Order(b); });
}

bool Percent(const char* id, float* value, float base, float low, float high, const char* tip)
{
	if (base <= 0.0f)
	{
		ImGui::TextDisabled("-");
		return false;
	}

	ImGui::PushID(id);

	const float button = ImGui::GetFrameHeight();
	const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
	float percent = *value / base * 100.0f;
	bool changed = false;

	if (ImGui::Button("-", ImVec2(button, 0.0f)))
	{
		percent = Snapped(percent, -kStepPercent);
		changed = true;
	}

	ImGui::SameLine(0.0f, gap);
	const float dragWidth = (std::max)(Ui::Scaled(60.0f),
		(std::min)(Ui::Scaled(160.0f), ImGui::GetContentRegionAvail().x) - button - gap);
	ImGui::SetNextItemWidth(dragWidth);
	changed = ImGui::DragFloat("##value", &percent, kDragSpeed, low, high, "%.0f%%") || changed;

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(Tr("%s\n\n100%% is this stage's default. Drag, use - and +, or double click "
			"to type any value."), Tr(tip));

	ImGui::SameLine(0.0f, gap);

	if (ImGui::Button("+", ImVec2(button, 0.0f)))
	{
		percent = Snapped(percent, kStepPercent);
		changed = true;
	}

	ImGui::PopID();

	if (!changed)
		return false;

	*value = base * (percent < 0.0f ? 0.0f : percent) / 100.0f;
	return true;
}

}

void StagesPanel::SyncRows()
{
	const std::string scanned = StageImport::ScannedGame() == nullptr
		? std::string() : StageImport::ScannedGame();
	const int count = StageImport::OfferCount();

	if (scanned == m_rowsFor && count == m_rowCount)
		return;

	m_rowsFor = scanned;
	m_rowCount = count;
	m_queue.clear();
	m_rows.assign(static_cast<size_t>(count < 0 ? 0 : count), Row());

	for (int i = 0; i < count; ++i)
	{
		const StageImport::Offer* const offer = StageImport::OfferAt(i);

		if (offer == nullptr)
			continue;

		strncpy_s(m_rows[i].name, offer->name.empty() ? offer->folder.c_str()
			: offer->name.c_str(), _TRUNCATE);
	}
}

void StagesPanel::Queue(int index)
{
	for (int waiting : m_queue)
	{
		if (waiting == index)
			return;
	}

	m_queue.push_back(index);
}

void StagesPanel::PumpQueue()
{
	if (m_queue.empty() || StageImport::IsBusy())
		return;

	std::vector<int> indices;
	std::vector<const char*> names;

	for (int index : m_queue)
	{
		if (index < 0 || index >= static_cast<int>(m_rows.size()))
			continue;

		indices.push_back(index);
		names.push_back(m_rows[index].name);
	}

	m_queue.clear();

	if (indices.empty())
		return;

	StageImport::InstallMany(indices.data(), names.data(), static_cast<int>(indices.size()));
}

void StagesPanel::OnClosed()
{
	m_thumbs.Release();
}

void StagesPanel::Draw()
{
	m_thumbs.BeginFrame();
	SyncRows();
	PumpQueue();

	if (ImGui::BeginTabBar("##stagetabs"))
	{
		if (ImGui::BeginTabItem(TrLabel("Installed stages")))
		{
			DrawPorted();
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem(TrLabel("Add stages")))
		{
			DrawSource();

			ImGui::Separator();
			DrawCustom();

			ImGui::Separator();
			DrawReplace();

			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem(TrLabel("Help")))
		{
			DrawHelp();
			ImGui::EndTabItem();
		}

		ImGui::EndTabBar();
	}

	DrawRestart();
}

void StagesPanel::DrawHidden()
{
	UiText::Muted("Hidden stages");

	if (!ExtraStages::Ready())
		return;

	if (ExtraStages::Count() == 0)
	{
		ImGui::TextDisabled(Tr("This game version has no hidden stages."));
		return;
	}

	for (int i = 0; i < ExtraStages::Count(); ++i)
	{
		const ExtraStages::Stage* const stage = ExtraStages::Get(i);

		if (stage == nullptr)
			continue;

		if (i > 0)
			ImGui::SameLine(0.0f, Ui::Scaled(kCheckboxGap));

		ImGui::PushID(stage->number);

		bool unlocked = stage->unlocked;
		char label[128] = {};

		sprintf_s(label, "%s##%d", stage->name.empty() ? "unnamed" : stage->name.c_str(),
			stage->number);

		if (ImGui::Checkbox(label, &unlocked))
			ExtraStages::SetUnlocked(stage->number, unlocked);

		if (ImGui::IsItemHovered())
			ImGui::SetTooltip(Tr("Stage %d, bg\\%s."), stage->number, stage->folder.c_str());

		ImGui::PopID();
	}
}

void StagesPanel::DrawSource()
{
	UiText::Muted("Take a stage from another game you have");

	ImGui::BeginDisabled(StageImport::IsBusy());

	if (ImGui::Button(TrLabel("Get stages from another fighting game")))
		m_sourceDialog.BeginFolder("Pick the game folder to take a stage from");

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help("Pick the folder a game is installed in and the mod reads its stage data. "
		"Nothing is downloaded and no UNI2 file is replaced."
		"\n\nFrench-Bread: UNI[st], UNI[cl-r], UNI Exe:Late, MELTY BLOOD: TYPE LUMINA and "
		"DENGEKI BUNKO FIGHTING CLIMAX IGNITION."
		"\n\nArc System Works: every stage of BLAZBLUE CROSS TAG BATTLE, and the stages of "
		"PERSONA 4 ARENA ULTIMAX and BLAZBLUE CENTRALFICTION.\nPERSONA 4 ARENA ULTIMAX stages are not "
		"perfect yet. Some of them work.\nNot every BLAZBLUE CENTRALFICTION stage may work yet.");

	std::string picked;

	if (m_sourceDialog.TakeResult(picked))
	{
		m_queue.clear();
		m_rowsFor.clear();
		m_rowCount = -1;
		StageImport::Scan(picked.c_str());
	}

	if (StageImport::IsBusy())
	{
		ImGui::ProgressBar(StageImport::Progress() / 100.0f, ImVec2(Ui::Scaled(240.0f), 0.0f));

		if (m_queue.empty())
			UiText::Warn("%s", StageImport::StatusText());
		else
			UiText::Warn("%s (%d more queued)", StageImport::StatusText(),
				static_cast<int>(m_queue.size()));

		return;
	}

	UiText::Muted("%s", StageImport::StatusText());
	DrawArcsys();
	DrawOffers();
}

void StagesPanel::DrawArcsys()
{
	const FbGameFolder::Game game = StageImport::ScannedKind();

	if (!FbGameFolder::IsArcsys(game))
		return;

	UiText::Muted("These stages convert with their motions, sprite animations, lights and the "
		"BLAZBLUE camera. To edit one, open it with the Mua add-on for Blender and import the result "
		"with the button below.");

	if (game == FbGameFolder::Game_P4U2)
	{
		UiText::Warn("PERSONA 4 ARENA ULTIMAX stages are not perfect yet. Some of them work, others may "
			"look wrong.");
		UiText::Warn("PERSONA 4 ARENA ULTIMAX places its camera where CROSS TAG BATTLE does, but its "
			"field of view was not checked. If a stage looks too big or too small, change its Size.");
		return;
	}

	if (game != FbGameFolder::Game_BBCF)
		return;

	UiText::Warn("Not every CENTRALFICTION stage may work yet. They use the CROSS TAG BATTLE camera, "
		"which was not checked against CENTRALFICTION. If one looks too big or too small, change its "
		"Size.");
}

void StagesPanel::DrawCustom()
{
	UiText::Muted("Install a stage");

	ImGui::BeginDisabled(StageImport::IsBusy());

	if (ImGui::Button(TrLabel("Import a stage folder")))
		m_customDialog.BeginFolder("Pick the folder holding the stage's files");

	ImGui::EndDisabled();

	std::string picked;

	if (m_customDialog.TakeResult(picked))
		StageImport::InstallFolder(picked.c_str(), nullptr);
}

void StagesPanel::DrawReplace()
{
	UiText::Muted("In place of one of the game's stages");

	if (ExtraStages::StageCount() == 0)
	{
		ImGui::TextDisabled(Tr("The game has not read its stage list yet."));
		return;
	}

	const auto titled = [](const ExtraStages::Stage& stage)
	{
		char title[160] = {};
		sprintf_s(title, "%d  %s", stage.number, stage.name.empty() ? stage.folder.c_str() : stage.name.c_str());

		return std::string(title);
	};

	std::vector<const ExtraStages::Stage*> gameStages;
	std::string preview = "Pick a stage";

	for (int i = 0; i < ExtraStages::StageCount(); ++i)
	{
		const ExtraStages::Stage* const stage = ExtraStages::StageAt(i);

		if (stage == nullptr || stage->number <= 0 || !StageLibrary::IsGameStage(stage->number))
			continue;

		gameStages.push_back(stage);

		if (stage->number == m_replaceNumber)
			preview = titled(*stage);
	}

	ImGui::SetNextItemWidth(Ui::Scaled(kPlacementWidth));

	if (ImGui::BeginCombo("##replace", preview.c_str()))
	{
		for (const ExtraStages::Stage* stage : gameStages)
		{
			if (ImGui::Selectable(titled(*stage).c_str(), stage->number == m_replaceNumber))
				m_replaceNumber = stage->number;
		}

		ImGui::EndCombo();
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(StageImport::IsBusy() || m_replaceDialog.IsRunning() || m_replaceNumber <= 0);

	if (ImGui::Button(TrLabel("Replace it with a stage folder")))
		m_replaceDialog.BeginFolder("Pick the folder holding the stage's files");

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help("The stage keeps its number, card, walls and selection flags, so it needs no free "
		"number. Only the look changes. An opponent without it sees UNI2's stage."
		"\n\nRestore, under Installed stages, brings the game's stage back.");

	std::string picked;

	if (m_replaceDialog.TakeResult(picked))
		StageImport::ReplaceFolder(picked.c_str(), m_replaceNumber);
}

void StagesPanel::DrawOffers()
{
	if (StageImport::OfferCount() == 0)
		return;

	DrawBackdropToggle();

	if (ImGui::Button(TrLabel("Add all")))
	{
		for (int i = 0; i < StageImport::OfferCount(); ++i)
		{
			if (Offered(i))
				Queue(i);
		}
	}

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Installs every stage in the list with the names shown. Stages that don't "
			"fit in the picker go into your library unticked."));
	}

	ImGui::SameLine();
	UiText::Muted("You can edit a name before adding it.");

	if (!ImGui::BeginTable("##stageoffers", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp |
		ImGuiTableFlags_ScrollY, ImVec2(0.0f, Ui::Scaled(kListHeight))))
	{
		return;
	}

	ImGui::TableSetupColumn(Tr("Folder"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kNumberColumn));
	ImGui::TableSetupColumn(Tr("Stage"));
	ImGui::TableSetupColumn(Tr("Size"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kSizeColumn));
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kActionColumn));
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();

	for (int i = 0; i < StageImport::OfferCount(); ++i)
	{
		if (!Offered(i))
			continue;

		ImGui::PushID(i);
		DrawOfferRow(i);
		ImGui::PopID();
	}

	ImGui::EndTable();
}

bool StagesPanel::Offered(int index) const
{
	const StageImport::Offer* const offer = StageImport::OfferAt(index);

	return offer != nullptr && (!offer->backdrop || g_modVals.showBbtagBackdrops);
}

void StagesPanel::DrawBackdropToggle()
{
	int backdrops = 0;

	for (int i = 0; i < StageImport::OfferCount(); ++i)
	{
		const StageImport::Offer* const offer = StageImport::OfferAt(i);
		backdrops += offer != nullptr && offer->backdrop ? 1 : 0;
	}

	if (backdrops == 0)
		return;

	char label[96] = {};
	sprintf_s(label, "Show Astral Heat and menu backgrounds (%d)##backdrops", backdrops);

	if (ImGui::Checkbox(label, &g_modVals.showBbtagBackdrops))
		Settings::SaveInt("Stages", "ShowBbtagBackdrops", g_modVals.showBbtagBackdrops ? 1 : 0);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("BBTAG draws these behind Astral Heats and on its menus, not in fights.\n"
			"Some make good stages, some look wrong from the fighting camera."));
	}
}

void StagesPanel::DrawOfferRow(int index)
{
	const StageImport::Offer* const offer = StageImport::OfferAt(index);

	if (offer == nullptr)
		return;

	ImGui::TableNextRow();

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(offer->folder.c_str());

	ImGui::TableNextColumn();

	if (index < static_cast<int>(m_rows.size()))
	{
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##name", m_rows[index].name, sizeof(m_rows[index].name),
			ImGuiInputTextFlags_CallbackCharFilter, FilterName);
	}

	ImGui::TableNextColumn();
	char size[32] = {};
	Megabytes(offer->bytes, size, sizeof(size));
	ImGui::TextUnformatted(size);

	ImGui::TableNextColumn();

	bool queued = false;

	for (int waiting : m_queue)
		queued = queued || waiting == index;

	if (queued)
	{
		ImGui::TextDisabled(Tr("queued"));
		return;
	}

	if (ImGui::SmallButton(TrLabel("Add")))
		Queue(index);
}

void StagesPanel::DrawRoom()
{
	const int budget = StageLibrary::SlotBudget();

	if (!BgCeiling::Lifted())
		UiText::Warn("Stage table: %s", BgCeiling::StatusText());

	if (BgGrade::Reached())
		UiText::Muted("Colour: %s.", BgGrade::StatusText());
	else
		UiText::Warn("Colour: %s", BgGrade::StatusText());

	const int scrolling = BgGrade::Scrolling();

	if (scrolling != 0)
		UiText::Muted("%d surface(s) of this stage scroll.", scrolling);

	UiText::Muted("Mipmaps: %s.", BgMipmaps::StatusText());
	UiText::Muted("Loading: %s.", ModFiles::LoadText());

	UiText::Muted("%d/%d stages.", StageLibrary::Total(), BgCeiling::Numbers());

	if (StageLibrary::ShownCount() >= budget)
		UiText::Warn("The picker is full at %d stage(s). Untick one to make room.", budget);

	DrawPlacement();
}

void StagesPanel::DrawPlacement()
{
	if (!g_modVals.advancedStages)
		return;

	const int stage = StagePlacement::Current();

	StagePlacement::Place place = {};

	if (stage < 0 || !StagePlacement::Of(stage, place))
		return;

	if (!ImGui::CollapsingHeader(TrLabel("Stage position and camera")))
		return;

	UiText::Muted("Moves the scenery and the camera for this stage only. The fighters stay where "
		"they are. Size is in the list below.");

	ImGui::PushItemWidth(Ui::Scaled(kPlacementWidth));

	bool changed = ImGui::DragFloat3("Position##placemove", place.position, kMoveSpeed,
		-kMostMove, kMostMove, "%.2f");

	changed |= ImGui::DragFloat(TrLabel("Field of view##placefov"), &place.fov, kFovSpeed,
		StagePlacement::kLeastFov, StagePlacement::kMostFov, "%.1f");
	HoverTip("In degrees. Wider shows more scenery around the fight, the fight keeps its size.");

	changed |= ImGui::DragFloat(TrLabel("Horizon##placehorizon"), &place.horizon, kHorizonSpeed,
		-kMostHorizon, kMostHorizon, "%.3f");
	HoverTip("Slides the view up or down without tilting it. Higher puts the horizon lower.");

	changed |= ImGui::DragFloat(TrLabel("Tilt##placetilt"), &place.tilt, kAngleSpeed, -kMostTilt, kMostTilt,
		"%.1f");
	HoverTip("In degrees. Tips the scenery toward or away from the camera.");

	changed |= ImGui::DragFloat(TrLabel("Turn##placeturn"), &place.turn, kAngleSpeed, -kMostTurn, kMostTurn,
		"%.1f");
	HoverTip("In degrees. Turns the scenery left or right around the fight.");

	ImGui::PopItemWidth();

	if (changed)
		StagePlacement::Set(stage, place);

	if (StagePlacement::Edited(stage))
	{
		ImGui::SameLine();

		if (ImGui::Button(TrLabel("Reset##placereset")))
			StagePlacement::Forget(stage);
	}

	UiText::Muted("%s.", StagePlacement::StatusText());
}

void StagesPanel::DrawTuning(int key, int slot)
{
	bool graded = !BgGrade::IsOff(key);

	if (ImGui::Checkbox(TrLabel("Use custom colour"), &graded))
		BgGrade::SetOff(key, !graded);

	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip(Tr("Untick to show this stage in UNI2's colour, without the mod's "
			"Brightness or Glow. Your values are kept for when you tick it again."));
	}

	BgGrade::Grade grade = BgGrade::Of(key);
	float glow = BgGrade::GlowOf(key);
	const float controlWidth = Ui::Scaled(190.0f);

	ImGui::BeginDisabled(!graded);

	ImGui::TextUnformatted(Tr("Brightness"));
	ImGui::SameLine(Ui::Scaled(110.0f));
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(controlWidth);

	if (Percent("##brightness", &grade.contrast, BgGrade::DefaultOf(key).contrast,
		kLeastBrightness, kMostBrightness, "How bright the whole stage is."))
	{
		BgGrade::Set(key, grade);
	}

	ImGui::EndGroup();

	ImGui::TextUnformatted(Tr("Glow"));
	ImGui::SameLine(Ui::Scaled(110.0f));
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(controlWidth);

	if (Percent("##glow", &glow, BgGrade::DefaultGlowOf(key), 0.0f, kMostGlow,
		"How strong the glowing parts are: lamps, glows, flares and light beams. The rest of the "
		"stage keeps its brightness."))
	{
		BgGrade::SetGlow(key, glow);
	}

	ImGui::EndGroup();

	ImGui::EndDisabled();

	StagePlacement::Place place = {};
	StagePlacement::Place shipped = {};

	if (slot < 0 || !StagePlacement::Of(slot, place) || !StagePlacement::Shipped(slot, shipped))
		return;

	ImGui::TextUnformatted(Tr("Size"));
	ImGui::SameLine(Ui::Scaled(110.0f));
	ImGui::BeginGroup();
	ImGui::SetNextItemWidth(controlWidth);

	float size = place.scale[0];

	if (Percent("##size", &size, shipped.scale[0], kLeastSize, kMostSize,
		"How big the scenery is around the fight. A bigger stage makes the fighters look smaller."))
	{
		Resize(place, size);
		StagePlacement::Set(slot, place);
	}

	ImGui::EndGroup();
}

void StagesPanel::DrawPorted()
{
	DrawHidden();
	ImGui::Separator();

	if (ExtraStages::StageCount() == 0 && StageLibrary::Count() == 0)
	{
		UiText::Muted("None yet.");
		return;
	}

	std::vector<Listed> rows;
	Gather(rows);

	int gameCount = 0;
	int addedCount = 0;

	for (const Listed& row : rows)
	{
		if (row.yours)
			++addedCount;
		else
			++gameCount;
	}

	ImGui::SetNextItemWidth(Ui::Scaled(200.0f));
	ImGui::InputTextWithHint("##stagesearch", Tr("Search stages"), m_search, sizeof(m_search));

	char allLabel[48] = {};
	char gameLabel[48] = {};
	char addedLabel[48] = {};
	sprintf_s(allLabel, "%s (%d)###stAll", Tr("All"), static_cast<int>(rows.size()));
	sprintf_s(gameLabel, "UNI2 (%d)###stUni2", gameCount);
	sprintf_s(addedLabel, "%s (%d)###stAdded", Tr("Added"), addedCount);

	ImGui::SameLine();
	if (DrawFilterPill(allLabel, m_filterMode == FilterMode::All))
		m_filterMode = FilterMode::All;

	ImGui::SameLine();
	if (DrawFilterPill(gameLabel, m_filterMode == FilterMode::Game))
		m_filterMode = FilterMode::Game;

	ImGui::SameLine();
	if (DrawFilterPill(addedLabel, m_filterMode == FilterMode::Added))
		m_filterMode = FilterMode::Added;

	ImGui::SameLine();
	UiText::Muted("%d/%d stages.", StageLibrary::Total(), BgCeiling::Numbers());

	const int budget = StageLibrary::SlotBudget();

	if (StageLibrary::ShownCount() >= budget)
		UiText::Warn("The picker is full at %d stage(s). Untick one to make room.", budget);

	std::vector<const Listed*> filtered;
	filtered.reserve(rows.size());

	for (const Listed& row : rows)
	{
		if (m_filterMode == FilterMode::Game && row.yours)
			continue;

		if (m_filterMode == FilterMode::Added && !row.yours)
			continue;

		if (!ContainsNoCase(row.name, m_search) && !ContainsNoCase(row.from, m_search))
			continue;

		filtered.push_back(&row);
	}

	const Listed* selectedRow = nullptr;

	for (const Listed* row : filtered)
	{
		if (row->key == m_selectedKey)
		{
			selectedRow = row;
			break;
		}
	}

	if (selectedRow == nullptr && !filtered.empty())
	{
		selectedRow = filtered.front();
		m_selectedKey = selectedRow->key;
	}

	ImGui::Spacing();

	const float restartReserve = StageImport::NeedsRestart() ? Ui::Scaled(52.0f) : 0.0f;
	const float bodyHeight = (std::max)(Ui::Scaled(240.0f),
		ImGui::GetContentRegionAvail().y - restartReserve);
	const int playing = ExtraStages::LoadedStage();

	if (ImGui::BeginChild("##stagelist", ImVec2(Ui::Scaled(kStageSidebarWidth), bodyHeight), ImGuiChildFlags_Borders))
	{
		if (filtered.empty())
		{
			UiText::Muted("No stages match the current filter.");
		}
		else
		{
			const ImVec2 thumb = Ui::Scaled(kStageThumbW, kStageThumbH);
			const float wrap = (std::max)(Ui::Scaled(100.0f),
				ImGui::GetContentRegionAvail().x - thumb.x - Ui::Scaled(20.0f));

			for (const Listed* row : filtered)
			{
				const bool selected = row->key == m_selectedKey;
				const bool inMatch = row->slot >= 0 && row->slot == playing;

				ImGui::PushID(row->key);

				if (ListRow::Begin(selected, thumb.y))
					m_selectedKey = row->key;

				ImDrawList* const draw = ImGui::GetWindowDrawList();
				const ImVec2 corner = ImGui::GetCursorScreenPos();
				const ImVec2 bottomRight(corner.x + thumb.x, corner.y + thumb.y);

				draw->AddRectFilled(corner, bottomRight, kStageThumbBackdrop, Ui::Scaled(kStageRounding));

				if (!m_thumbs.Draw(draw, row->key, row->slot, row->id, row->yours, row->replaced, corner, thumb, false))
					DrawThumbFallback(draw, corner, bottomRight, row->slot, row->key);

				draw->AddRect(corner, bottomRight,
					ImGui::GetColorU32(inMatch ? ModStyle::kAccent : ModStyle::kCardEdge),
					Ui::Scaled(kStageRounding));
				ImGui::Dummy(thumb);

				ImGui::SameLine();

				char detail[96] = {};

				if (row->slot >= 0)
				{
					sprintf_s(detail, "#%d  %s%s", row->slot,
						row->yours ? (row->shown ? "" : "off - ") : (row->replaced ? "replaced - " : "UNI2"),
						inMatch ? "  [Live]" : "");
				}
				else
				{
					sprintf_s(detail, "%s", Tr("Off"));
				}

				ListRow::Texts(row->name.c_str(), detail, wrap);

				if (ImGui::BeginPopup(ListRow::kMenu))
				{
					m_selectedKey = row->key;

					if (row->yours)
					{
						bool shown = row->shown;

						if (ImGui::MenuItem(TrLabel("Enabled"), nullptr, shown, !StageImport::IsBusy()))
							StageImport::SetInGame(row->id, !shown);

						if (ImGui::MenuItem(TrLabel("Rename"), nullptr, false, !StageImport::IsBusy()))
							BeginRename(row->id, row->name);
					}

					if (ImGui::MenuItem(TrLabel("Advanced"), nullptr, false, !StageImport::IsBusy()))
						ShowFields(row->yours ? row->id : row->slot, row->slot, row->name);

					if (row->replaced && ImGui::MenuItem(TrLabel("Restore"), nullptr, false, !StageImport::IsBusy()))
						StageImport::Restore(row->slot);

					if (row->yours && ImGui::MenuItem(TrLabel("Remove"), nullptr, false, !StageImport::IsBusy()))
						StageImport::Remove(row->id);

					ImGui::EndPopup();
				}

				ImGui::PopID();
			}
		}
	}

	ImGui::EndChild();
	ImGui::SameLine();

	if (ImGui::BeginChild("##stagedetail", ImVec2(0.0f, bodyHeight), ImGuiChildFlags_Borders))
	{
		if (selectedRow == nullptr)
		{
			UiText::Muted("Pick a stage on the left.");
		}
		else
		{
			const Listed& row = *selectedRow;
			const bool inMatch = row.slot >= 0 && row.slot == playing;
			const ImVec2 previewBox = Ui::Scaled(kStagePreviewW, kStagePreviewH);

			ImGui::PushID(row.key);

			ImDrawList* const draw = ImGui::GetWindowDrawList();
			const ImVec2 corner = ImGui::GetCursorScreenPos();
			const ImVec2 bottomRight(corner.x + previewBox.x, corner.y + previewBox.y);

			draw->AddRectFilled(corner, bottomRight, kStageThumbBackdrop, Ui::Scaled(6.0f));

			if (!m_thumbs.Draw(draw, row.key, row.slot, row.id, row.yours, row.replaced, corner, previewBox, true))
				DrawThumbFallback(draw, corner, bottomRight, row.slot, row.key);

			draw->AddRect(corner, bottomRight,
				ImGui::GetColorU32(inMatch ? ModStyle::kAccent : ModStyle::kCardEdge),
				Ui::Scaled(6.0f));
			ImGui::Dummy(previewBox);

			ImGui::SameLine(0.0f, Ui::Scaled(14.0f));
			ImGui::BeginGroup();

			const bool renaming = row.yours && row.id == m_renaming;

			if (renaming)
			{
				DrawRename(row.id);
			}
			else
			{
				BoldText::Draw(draw, ImGui::GetCursorScreenPos(),
					ImGui::GetColorU32(inMatch ? kPlayingText : ModStyle::kText), row.name.c_str());
				ImGui::Dummy(BoldText::Size(row.name.c_str()));
			}

			if (row.slot >= 0)
				UiText::Muted("Stage #%d - %s", row.slot, row.from.c_str());
			else
				UiText::Muted("%s", row.from.c_str());

			if (inMatch)
				UiText::Good("Currently loaded in battle.");

			ImGui::Spacing();

			if (row.yours)
			{
				bool shown = row.shown;
				ImGui::BeginDisabled(StageImport::IsBusy());

				if (ImGui::Checkbox(TrLabel("Enabled in stage select"), &shown))
					StageImport::SetInGame(row.id, shown);

				ImGui::EndDisabled();
				ImGui::Spacing();
			}

			ImGui::BeginDisabled(StageImport::IsBusy());
			AdvancedButton(row.yours ? row.id : row.slot, row.slot, row.name);

			if (row.yours)
			{
				ImGui::SameLine();

				if (ImGui::SmallButton(TrLabel("Rename")))
					BeginRename(row.id, row.name);

				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip(Tr("Changes the name the stage list shows.\nThe game's stage select picks it up after a restart."));

				ImGui::SameLine();

				if (ImGui::SmallButton(TrLabel("Remove")))
					StageImport::Remove(row.id);
			}

			if (row.replaced)
			{
				ImGui::SameLine();

				if (ImGui::SmallButton(TrLabel("Restore")))
					StageImport::Restore(row.slot);

				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip(Tr("Deletes Mods\\bg\\bg%03d, so UNI2's stage comes back."), row.slot);
			}

			ImGui::EndDisabled();

			const BgGrade::Grade grade = BgGrade::Of(row.key);
			const BgGrade::Grade untouched = BgGrade::DefaultOf(row.key);
			const bool moved = row.slot >= 0 && StagePlacement::Edited(row.slot);

			ImGui::SameLine();
			ImGui::BeginDisabled(grade.contrast == untouched.contrast
				&& BgGrade::GlowOf(row.key) == BgGrade::DefaultGlowOf(row.key) && !moved);

			if (ImGui::SmallButton(TrLabel("Default")))
			{
				BgGrade::Forget(row.key);

				if (moved)
					StagePlacement::Forget(row.slot);
			}

			ImGui::EndDisabled();

			ImGui::Spacing();
			ImGui::SeparatorText(Tr("Colour and size"));
			DrawTuning(row.key, row.slot);

			ImGui::EndGroup();
			ImGui::PopID();

			ImGui::Spacing();
			ImGui::Separator();
			DrawRoom();

			if (StageObjects::Loads() != 0)
			{
				if (StageObjects::Failures() == 0)
					UiText::Muted("Object layer: %s", StageObjects::StatusText());
				else
					UiText::Warn("Object layer: %s", StageObjects::StatusText());
			}
		}
	}

	ImGui::EndChild();
}

void StagesPanel::BeginRename(int id, const std::string& name)
{
	m_renaming = id;
	m_focusName = true;
	strncpy_s(m_newName, name.c_str(), _TRUNCATE);
}

void StagesPanel::DrawRename(int id)
{
	if (m_focusName)
	{
		ImGui::SetKeyboardFocusHere();
		m_focusName = false;
	}

	ImGui::SetNextItemWidth(-1.0f);

	const bool entered = ImGui::InputText("##rename", m_newName, sizeof(m_newName),
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
		ImGuiInputTextFlags_CallbackCharFilter, FilterName);

	if (entered)
	{
		StageImport::SetName(id, m_newName);
		m_renaming = -1;
		return;
	}

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(Tr("Enter saves. Esc cancels."));

	if (ImGui::IsItemDeactivated())
		m_renaming = -1;
}

void StagesPanel::DrawHelp()
{
	ImGui::SeparatorText(Tr("Adding a stage"));

	UiText::Muted("Take one from MELTY BLOOD: TYPE LUMINA, MELTY BLOOD Actress Again Current Code, "
		"UNI[st], UNI[cl-r], UNI Exe:Late, DFCI, "
		"BLAZBLUE CROSS TAG BATTLE, BLAZBLUE CENTRALFICTION or PERSONA 4 ARENA ULTIMAX, or import a "
		"folder you made in "
		"Blender. Nothing is downloaded and none of the game's files are replaced.");

	ImGui::SeparatorText(Tr("Hidden stages"));

	UiText::Muted("The game has two stages it never lists: the altar brought over from UNI and a "
		"debug stage. Tick one to put it back on the list.");

	ImGui::SeparatorText(Tr("The picker"));

	UiText::Muted("Installed stages stay in Mods\\bg, and you can keep as many as you like. The "
		"picker holds %d of them at a time, and Enabled chooses which. When it is full, new stages "
		"still install but unticked, so untick one you don't play and tick the new one. Only Remove "
		"deletes files.", StageLibrary::SlotBudget());

	ImGui::SeparatorText(Tr("Restarting"));

	UiText::Muted("The game reads its stage list only at startup. After adding or removing a "
		"stage, use the restart button at the bottom. Colour changes apply right away.");

	ImGui::SeparatorText(Tr("Brightness, Glow and Size"));

	UiText::Muted("These columns show when Advanced stage options is ticked, in the mod window under "
		"Config. Each one is a percentage of that stage's default, so 100%% is always the stage "
		"as it comes. Brightness lights the whole stage. Glow changes only the glowing parts: lamps, "
		"flares and light beams. Size is how big the scenery is around the fight. Drag a value, use "
		"- and +, or double click it to type any number. Default puts one stage back.");

	ImGui::SeparatorText(Tr("The list"));

	UiText::Muted("A green name is the stage playing right now. UNI2's stages can be "
		"recoloured but not removed. Their Advanced changes are kept in Mods\\bg\\base.");

	ImGui::SeparatorText(Tr("Replacing a game stage"));

	UiText::Muted("Add stages can put a stage folder in place of one of UNI2's. It keeps the "
		"game's number, card and walls. Restore brings the game's stage back.");

	ImGui::SeparatorText(Tr("Online"));

	UiText::Muted("An added stage is only on your machine, so an opponent is never offered it: they get "
		"the game's first stage while you keep playing on yours. A stage they ask for that this game "
		"does not have plays as the game's first stage here. A replaced stage keeps the game's number, "
		"so an opponent without it sees UNI2's. In a Player Match room the same holds for every "
		"member. Online, Random picks only from UNI2's stages. Colour settings are never sent.");

	UiText::Muted("%s", OnlineStage::StatusText());
	UiText::Muted("Rooms: %s", RoomStage::StatusText());

	ImGui::SeparatorText(Tr("Blender"));

	UiText::Muted("The add-on that opens and saves a stage is in the mod's source repository, "
		"under resource\\blender, with a README next to it.");
}

void StagesPanel::DrawRestart()
{
	if (!StageImport::NeedsRestart())
		return;

	RestartPrompt::Draw("The game reads its stage list only at startup. Restart to see your changes "
		"in the picker.");
}

