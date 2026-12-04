#pragma once

#include "Palette/PaletteFile.h"

#include <string>
#include <vector>

class PaletteCreditField
{
public:
	void Prefill(const std::vector<std::string>& fileAuthors);
	void Clear();
	void Draw();
	std::vector<std::string> Resolve(const std::vector<std::string>& fileAuthors) const;

private:
	char m_text[PaletteFile::kCreatorLength] = {};
	bool m_typedForAll = false;
};
