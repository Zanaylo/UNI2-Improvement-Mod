#pragma once

#include "Core/AsyncFileDialog.h"
#include "Game/Audio/CoverPaths.h"
#include "Overlay/Widgets/CoverArt.h"

#include <string>

class CoverPicker
{
public:
	explicit CoverPicker(CoverArt& art) : m_art(art) {}

	bool DrawMenuItems(CoverPaths::Kind kind, const std::string& name);
	void Update();
	void SetCover(CoverPaths::Kind kind, const std::string& name, const std::string& image);

	void DrawStatus() const;
	void SetStatus(bool good, const std::string& text);

private:
	CoverArt& m_art;
	AsyncFileDialog m_dialog;
	CoverPaths::Kind m_kind = CoverPaths::Kind::Tag;
	std::string m_name;
	std::string m_status;
	bool m_statusGood = true;
};
