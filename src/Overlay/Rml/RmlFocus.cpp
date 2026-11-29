#include "Overlay/Rml/RmlFocus.h"

#include <cctype>

namespace {

bool SameNoCase(const std::string& text, const char* word)
{
	size_t i = 0;

	for (; word[i] != '\0'; ++i)
	{
		if (i >= text.size() || std::tolower(static_cast<unsigned char>(text[i])) != word[i])
			return false;
	}

	return i == text.size();
}

}

bool RmlFocus::TakesText(const std::string& tag, const std::string& type)
{
	if (SameNoCase(tag, "textarea"))
		return true;

	if (!SameNoCase(tag, "input"))
		return false;

	return type.empty() || SameNoCase(type, "text") || SameNoCase(type, "password");
}
