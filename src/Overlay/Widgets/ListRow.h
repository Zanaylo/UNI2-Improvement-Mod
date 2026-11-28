#pragma once

namespace ListRow
{
	constexpr const char* kMenu = "##rowmenu";

	bool Begin(bool selected, float height);
	void Texts(const char* label, const char* detail, float wrapWidth);
}
