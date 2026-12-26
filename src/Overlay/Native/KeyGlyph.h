#pragma once

namespace KeyGlyph
{
	void Observe();
	bool UsesPad();

	float Width(int function, float size);
	float Draw(int function, float x, float y, float size);
}
