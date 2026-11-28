#include "Overlay/Panels/TrainingSetupsPanel.h"

#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Palette/PaletteManager.h"
#include "Training/Setups/SetupCodec.h"
#include "Training/Setups/SetupStore.h"
#include "Training/Setups/TrainingSetups.h"
#include "Training/TrainingItems.h"
#include "Training/TrainingVisibility.h"

#include <Windows.h>
#include <imgui.h>

#include <cstdio>

namespace {

constexpr char kSavePopup[] = "##savesetup";
constexpr float kTableHeight = 180.0f;
constexpr float kDateColumn = 120.0f;
constexpr float kTypeColumn = 200.0f;

std::string PairLabel(int homeChara, int dummyChara)
{
	return TrFormat("%s vs %s", PaletteManager::GetCharaName(homeChara), PaletteManager::GetCharaName(dummyChara));
}

std::string TypeLabel(const SetupList::Entry& entry)
{
	if (entry.scope == TrainingSetup::Scope::General)
		return Tr("General");

	return PairLabel(entry.homeChara, entry.dummyChara);
}

std::string Now()
{
	SYSTEMTIME now = {};
	GetLocalTime(&now);

	char text[32] = {};
	sprintf_s(text, "%04u-%02u-%02u %02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute);
	return text;
}

const char* ProblemOf(SetupCodec::Result result)
{
	switch (result)
	{
	case SetupCodec::Result::Ok:
		return nullptr;
	case SetupCodec::Result::NewerFormat:
		return TrKey("This code was made by a newer version of the mod.");
	case SetupCodec::Result::Damaged:
		return TrKey("This code is damaged or incomplete.");
	default:
		return TrKey("This is not a training setup code.");
	}
}

}

void TrainingSetupsPanel::Draw()
{
	if (!TrainingVisibility::IsAvailable(TrainingItems::Item_TrainingSetups))
		return;

	if (!ImGui::TreeNode(TrLabel("Training setups")))
		return;

	EnsureLoaded();

	UiText::Help("Saves the game's training menu settings (gauges, counter hit, dummy, recovery, display) "
		"as a code you can share. A pair setup also keeps the reversal actions and the dummy recordings, "
		"and only applies to the same two characters. The characters themselves are never changed.");

	int homeChara = -1;
	int dummyChara = -1;
	TrainingSetups::CurrentPair(homeChara, dummyChara);

	const char* const blocked = TrainingSetups::BlockedReason();

	DrawScopeChoice(homeChara, dummyChara);
	DrawButtons(blocked);
	DrawCodeField();

	if (blocked != nullptr)
		UiText::Warn("%s", blocked);
	else if (!m_status.empty() && m_statusGood)
		UiText::Good("%s", m_status.c_str());
	else if (!m_status.empty())
		UiText::Warn("%s", m_status.c_str());

	DrawSaveNamePopup();
	DrawTable(homeChara, dummyChara);

	ImGui::TreePop();
}

void TrainingSetupsPanel::EnsureLoaded()
{
	if (m_loaded)
		return;

	m_entries = SetupStore::Load();
	m_loaded = true;
}

void TrainingSetupsPanel::DrawScopeChoice(int homeChara, int dummyChara)
{
	if (ImGui::RadioButton(TrLabel("General"), m_scope == TrainingSetup::Scope::General))
		m_scope = TrainingSetup::Scope::General;

	ImGui::SameLine();

	const std::string pair = TrFormat("Pair: %s", PairLabel(homeChara, dummyChara).c_str());

	if (ImGui::RadioButton(pair.c_str(), m_scope == TrainingSetup::Scope::Pair))
		m_scope = TrainingSetup::Scope::Pair;
}

void TrainingSetupsPanel::DrawButtons(const char* blocked)
{
	ImGui::BeginDisabled(blocked != nullptr);

	if (ImGui::Button(TrLabel("Generate")))
		Generate();

	ImGui::SameLine();
	ImGui::BeginDisabled(!m_codeValid);

	if (ImGui::Button(TrLabel("Apply")))
		ApplyCode();

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Save")))
	{
		m_saveName[0] = '\0';
		ImGui::OpenPopup(kSavePopup);
	}

	ImGui::EndDisabled();
}

void TrainingSetupsPanel::DrawCodeField()
{
	ImGui::SetNextItemWidth(-FLT_MIN);

	if (ImGui::InputTextWithHint("##setupcode", Tr("Paste a code here"), m_code.data(), m_code.size()))
		ReadCode();

	if (m_code[0] == '\0')
		return;

	if (!m_codeValid)
	{
		UiText::Warn("%s", m_codeProblem);
		return;
	}

	if (m_decoded.scope == TrainingSetup::Scope::General)
	{
		UiText::Muted("%s", TrKey("Code: general settings"));
		return;
	}

	UiText::Muted("Code: pair %s, %d recording(s)", PairLabel(m_decoded.homeChara, m_decoded.dummyChara).c_str(),
		TrainingSetup::RecordingCount(m_decoded));
}

void TrainingSetupsPanel::DrawSaveNamePopup()
{
	if (!ImGui::BeginPopup(kSavePopup))
		return;

	ImGui::TextUnformatted(Tr("Setup name"));
	Ui::SetItemWidth(240.0f);

	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();

	const bool entered = ImGui::InputText("##setupname", m_saveName, sizeof(m_saveName),
		ImGuiInputTextFlags_EnterReturnsTrue);
	const std::string name = SetupList::CleanName(m_saveName);

	ImGui::BeginDisabled(name.empty());

	if (ImGui::Button(TrLabel("Save")) || (entered && !name.empty()))
	{
		SaveCurrent(name);
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndDisabled();
	ImGui::SameLine();

	if (ImGui::Button(TrLabel("Cancel")))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();
}

void TrainingSetupsPanel::DrawTable(int homeChara, int dummyChara)
{
	if (m_entries.empty())
	{
		UiText::Muted("%s", TrKey("No saved setups yet."));
		return;
	}

	if (!ImGui::BeginTable("##setups", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
		ImVec2(0.0f, Ui::Scaled(kTableHeight))))
	{
		return;
	}

	ImGui::TableSetupColumn(Tr("Name"));
	ImGui::TableSetupColumn(Tr("Type"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kTypeColumn));
	ImGui::TableSetupColumn(Tr("Date"), ImGuiTableColumnFlags_WidthFixed, Ui::Scaled(kDateColumn));
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();

	int deleted = -1;

	for (int index = 0; index < static_cast<int>(m_entries.size()); ++index)
	{
		ImGui::PushID(index);
		DrawRow(index, SetupList::FitsPair(m_entries[index], homeChara, dummyChara));

		if (ImGui::BeginPopupContextItem("##row"))
		{
			if (ImGui::MenuItem(TrLabel("Delete")))
				deleted = index;

			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	ImGui::EndTable();

	if (deleted >= 0)
		Delete(deleted);
}

void TrainingSetupsPanel::DrawRow(int index, bool fits)
{
	const SetupList::Entry& entry = m_entries[index];

	ImGui::TableNextRow();
	ImGui::TableNextColumn();

	if (!fits)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

	if (ImGui::Selectable(entry.name.c_str(), m_selected == index, ImGuiSelectableFlags_SpanAllColumns))
	{
		m_selected = index;
		ShowCode(entry.code);
	}

	if (!fits && ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", TrFormat("For %s only", PairLabel(entry.homeChara, entry.dummyChara).c_str()).c_str());

	ImGui::TableNextColumn();
	ImGui::TextUnformatted(TypeLabel(entry).c_str());
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(entry.created.c_str());

	if (!fits)
		ImGui::PopStyleColor();
}

void TrainingSetupsPanel::Generate()
{
	TrainingSetup::Setup setup;
	const char* error = nullptr;

	if (!TrainingSetups::Capture(m_scope, setup, error))
	{
		SetStatus(false, error);
		return;
	}

	const std::string code = SetupCodec::Encode(setup);
	ShowCode(code);
	ImGui::SetClipboardText(code.c_str());
	SetStatus(true, TrKey("Code generated and copied."));
}

void TrainingSetupsPanel::ApplyCode()
{
	const char* error = nullptr;

	if (!TrainingSetups::Apply(m_decoded, error))
	{
		SetStatus(false, error);
		return;
	}

	SetStatus(true, TrKey("Settings applied."));
}

void TrainingSetupsPanel::SaveCurrent(const std::string& name)
{
	TrainingSetup::Setup setup;
	const char* error = nullptr;

	if (!TrainingSetups::Capture(m_scope, setup, error))
	{
		SetStatus(false, error);
		return;
	}

	SetupList::Entry entry;
	entry.name = name;
	entry.scope = setup.scope;
	entry.homeChara = setup.homeChara;
	entry.dummyChara = setup.dummyChara;
	entry.created = Now();
	entry.code = SetupCodec::Encode(setup);

	m_entries.push_back(entry);
	m_selected = static_cast<int>(m_entries.size()) - 1;
	ShowCode(entry.code);
	Persist();
}

void TrainingSetupsPanel::Delete(int index)
{
	m_entries.erase(m_entries.begin() + index);
	m_selected = -1;
	Persist();
}

void TrainingSetupsPanel::ShowCode(const std::string& code)
{
	strncpy_s(m_code.data(), m_code.size(), code.c_str(), _TRUNCATE);
	ReadCode();
}

void TrainingSetupsPanel::ReadCode()
{
	m_status.clear();
	m_codeProblem = ProblemOf(SetupCodec::Decode(m_code.data(), m_decoded));
	m_codeValid = m_codeProblem == nullptr;
}

void TrainingSetupsPanel::Persist()
{
	if (SetupStore::Save(m_entries))
	{
		SetStatus(true, TrKey("Saved."));
		return;
	}

	SetStatus(false, TrKey("The list of setups could not be saved."));
}

void TrainingSetupsPanel::SetStatus(bool good, const char* english)
{
	m_statusGood = good;
	m_status = english != nullptr ? english : "";
}
