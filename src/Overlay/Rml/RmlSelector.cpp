#include "Overlay/Rml/RmlSelector.h"

#include <cctype>

bool RmlSelector::IsPlainId(const std::string& text)
{
	if (text.empty())
		return false;

	for (const char c : text)
	{
		if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_')
			return false;
	}

	return true;
}
