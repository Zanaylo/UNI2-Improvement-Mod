#include "Game/Lobby/OpponentLogText.h"

#include <cstdio>
#include <cstring>

namespace {

constexpr size_t kLineBytes = 256;

const char* FieldOrEmptyMark(const char* field)
{
	return field[0] != '\0' ? field : OpponentLogText::kEmptyMark;
}

}

std::string OpponentLogText::Format(const OpponentLog::Entry* entries, int count)
{
	std::string text;

	if (entries == nullptr)
		return text;

	for (int i = 0; i < count; ++i)
	{
		const OpponentLog::Entry& entry = entries[i];
		char line[kLineBytes] = {};

		sprintf_s(line, "%llu\t%d\t%d\t%d\t%d\t%d\t%s\t%s\t%d\t%d\r\n",
			static_cast<unsigned long long>(entry.steamId), entry.encounters,
			entry.lastCharaLeft, entry.lastCharaRight, entry.lastPing, entry.bestPing,
			FieldOrEmptyMark(entry.lastSeen), FieldOrEmptyMark(entry.name), entry.wins, entry.losses);
		text += line;
	}

	return text;
}

bool OpponentLogText::IsEmptyMark(const char* field)
{
	return strcmp(field, kEmptyMark) == 0;
}
