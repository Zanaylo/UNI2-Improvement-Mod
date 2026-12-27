#include "Overlay/Panels/SoundEffectsImport.h"

#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Game/Audio/VoiceImport.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

#include <cstdio>

void SoundEffectsImport::Draw()
{
	std::string picked;

	if (m_folder.TakeResult(picked) && !picked.empty())
		TakeFolder(picked);

	const bool busy = VoiceImport::IsBusy();

	ImGui::BeginDisabled(busy);

	if (ImGui::Button(TrLabel("Get the sound effects from UNI...")) && !m_folder.IsRunning())
		m_folder.BeginFolder("Pick an UNDER NIGHT IN-BIRTH folder");

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help("Pick a folder with UNIclr.exe, UNIst.exe or UNIEL.exe. The hits, guards, shields and move "
		"sounds that UNI2 re-recorded go back to that game's version, for every character. Menu sounds stay. "
		"To undo it, open Voices and sound, go to Packs and untick the pack.");

	if (m_status[0] != '\0')
		UiText::Warn("%s", m_status);

	if (!m_started)
		return;

	if (busy)
		ImGui::ProgressBar(VoiceImport::Progress() / 100.0f, Ui::Scaled(220.0f, 0.0f));

	UiText::Muted("%s", VoiceImport::StatusText());
}

void SoundEffectsImport::TakeFolder(const std::string& picked)
{
	m_status[0] = '\0';
	m_started = false;

	const VoiceImport::Source source = VoiceImport::Detect(picked.c_str());

	if (!VoiceImport::IsSupported(source) || source == VoiceImport::Source_VoiceMod)
	{
		sprintf_s(m_status, "that folder holds %s", VoiceImport::SourceName(source));
		return;
	}

	m_started = VoiceImport::BeginEffects(picked.c_str());
}
