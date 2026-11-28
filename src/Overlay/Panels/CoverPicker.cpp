#include "Overlay/Panels/CoverPicker.h"

#include "Core/Text/Language.h"
#include "Core/Text/TrKey.h"
#include "Game/Audio/MusicCovers.h"
#include "Overlay/Widgets/UiText.h"

#include <imgui.h>

namespace {

constexpr char kImageFilter[] = "Images\0*.png;*.jpg;*.jpeg;*.bmp\0\0";

}

bool CoverPicker::DrawMenuItems(CoverPaths::Kind kind, const std::string& name)
{
	if (ImGui::MenuItem(TrLabel("Choose image...")) && !m_dialog.IsRunning())
	{
		m_kind = kind;
		m_name = name;
		m_dialog.BeginOpen(Tr("Choose a cover"), kImageFilter);
	}

	ImGui::BeginDisabled(!m_art.Has(kind, name));
	const bool removed = ImGui::MenuItem(TrLabel("Remove cover"));
	ImGui::EndDisabled();

	if (!removed)
		return false;

	MusicCovers::Clear(kind, name);
	m_art.Forget(kind, name);
	SetStatus(true, TrKey("Cover removed."));
	return true;
}

void CoverPicker::Update()
{
	std::string picked;

	if (!m_dialog.TakeResult(picked) || picked.empty())
		return;

	SetCover(m_kind, m_name, picked);
}

void CoverPicker::SetCover(CoverPaths::Kind kind, const std::string& name, const std::string& image)
{
	std::string error;

	if (!MusicCovers::Set(kind, name, image, error))
	{
		SetStatus(false, error);
		return;
	}

	m_art.Forget(kind, name);
	SetStatus(true, TrKey("Cover changed."));
}

void CoverPicker::DrawStatus() const
{
	if (m_status.empty())
		return;

	if (m_statusGood)
		UiText::Muted("%s", m_status.c_str());
	else
		UiText::Warn("%s", m_status.c_str());
}

void CoverPicker::SetStatus(bool good, const std::string& text)
{
	m_statusGood = good;
	m_status = text;
}
