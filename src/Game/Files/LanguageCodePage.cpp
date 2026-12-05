#include "Game/Files/LanguageCodePage.h"

namespace {

struct Entry
{
	const char* language;
	unsigned int codePage;
};

constexpr unsigned int kJapanese = 932;
constexpr unsigned int kWestern = 1252;

// Read from each language's stringfile_tutorial.csv in the game's archive.
constexpr Entry kCodePages[] = {
	{ "", kJapanese },
	{ "Japanese", kJapanese },
	{ "Korean", 949 },
	{ "S_Chinese", 936 },
	{ "T_Chinese", 950 },
};

}

unsigned int LanguageCodePage::Of(const std::string& language)
{
	for (const Entry& entry : kCodePages)
	{
		if (language == entry.language)
			return entry.codePage;
	}

	return kWestern;
}
