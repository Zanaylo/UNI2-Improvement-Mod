#include "Game/Files/GameLanguage.h"

#include "Core/Config/IniStore.h"
#include "Core/utils.h"
#include "Game/Files/LanguageCodePage.h"

namespace {

constexpr const char* kLanguageFile = "\\Save\\unist.ini";
constexpr const char* kLanguageSection = "System";
constexpr const char* kLanguageKey = "Language";

}

std::string GameLanguage::Name()
{
	char language[64] = {};
	Ini::GetString(kLanguageSection, kLanguageKey, "", language, sizeof(language),
		(GetModDirectory() + kLanguageFile).c_str());

	return language;
}

unsigned int GameLanguage::CodePage()
{
	return LanguageCodePage::Of(Name());
}
