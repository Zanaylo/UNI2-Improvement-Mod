#pragma once

namespace PalettesPanel
{
	enum Section
	{
		Section_Palette,
		Section_Native,
		Section_PlayerCard,
		Section_Legacy,
		Section_COUNT
	};

	void DrawSection(Section section);
	bool Shows(Section section);
	void Release();
}
