#include "Game/Missions/SkillWords.h"

namespace {

constexpr const char* kListStart = "local skillList";
constexpr const char* kNextDeclaration = "local ";
constexpr const char* kKeyOpen = "\t[\"";
constexpr const char* kKeyClose = "\"]";

bool StartsWith(const std::string& line, const char* prefix)
{
	return line.compare(0, std::char_traits<char>::length(prefix), prefix) == 0;
}

bool KeyOf(const std::string& line, std::string& outKey)
{
	if (!StartsWith(line, kKeyOpen))
		return false;

	const size_t from = std::char_traits<char>::length(kKeyOpen);
	const size_t close = line.find(kKeyClose, from);

	if (close == std::string::npos || close == from)
		return false;

	outKey = line.substr(from, close - from);
	return true;
}

}

int SkillWords::Load(const std::string& defineText)
{
	m_words.clear();

	const size_t start = defineText.find(kListStart);

	if (start == std::string::npos)
		return 0;

	size_t at = defineText.find('\n', start);

	while (at != std::string::npos && at + 1 < defineText.size())
	{
		const size_t from = at + 1;
		at = defineText.find('\n', from);

		std::string line = defineText.substr(from, at == std::string::npos ? std::string::npos : at - from);

		if (!line.empty() && line.back() == '\r')
			line.pop_back();

		if (StartsWith(line, kNextDeclaration))
			break;

		std::string key;

		if (KeyOf(line, key))
			m_words.insert(key);
	}

	return Count();
}

bool SkillWords::Has(const std::string& word) const
{
	return m_words.count(word) != 0;
}

int SkillWords::Count() const
{
	return static_cast<int>(m_words.size());
}
