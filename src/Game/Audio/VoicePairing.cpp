#include "Game/Audio/VoicePairing.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace {

constexpr int kNone = -1;
constexpr int kShoutRunes = 2;
constexpr int kLeastShared = 5;
constexpr float kCloseEnough = 0.85f;
constexpr int kMostLonger = 3;

struct Kind
{
	const char* part;
	const char* name;
};

constexpr Kind kKinds[] = {
	{ u8"弱攻撃", "light" },
	{ u8"中攻撃", "medium" },
	{ u8"強攻撃", "heavy" },
	{ u8"登場", "intro" },
	{ "Standby", "intro" },
	{ u8"決着勝利", "win" },
	{ "WinPattern", "win" },
	{ u8"タイムアップ敗北", "time up" },
	{ u8"ラウンド勝利", "round" },
	{ u8"決着ＫＯ", "ko" },
	{ u8"ガード", "guard" },
	{ u8"やられ", "hurt" },
	{ u8"アサルト", "step" },
	{ u8"回避", "step" },
	{ "41236SP", "infinite worth" },
	{ "IWE", "infinite worth" },
	{ "Mv_Atk", "normal move" },
	{ "Mv_Skill", "special move" },
};

using Lines = std::vector<VoicePairing::Line>;

std::string KindOf(const std::string& situation)
{
	for (const Kind& kind : kKinds)
	{
		if (situation.find(kind.part) != std::string::npos)
			return kind.name;
	}

	return situation;
}

bool SameSituation(const VoicePairing::Line& left, const VoicePairing::Line& right)
{
	for (const std::string& name : left.uses.names)
	{
		if (std::find(right.uses.names.begin(), right.uses.names.end(), name) != right.uses.names.end())
			return true;
	}

	return false;
}

bool SameKind(const VoicePairing::Line& left, const VoicePairing::Line& right)
{
	for (const std::string& mine : left.uses.names)
	{
		for (const std::string& other : right.uses.names)
		{
			if (KindOf(mine) == KindOf(other))
				return true;
		}
	}

	return false;
}

int Runes(const std::string& text)
{
	return static_cast<int>(std::count_if(text.begin(), text.end(),
		[](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
}

std::vector<std::string> Letters(const std::string& text)
{
	std::vector<std::string> out;

	for (char c : text)
	{
		if (out.empty() || (static_cast<unsigned char>(c) & 0xc0) != 0x80)
			out.emplace_back();

		out.back().push_back(c);
	}

	return out;
}

int SharedInOrder(const std::vector<std::string>& left, const std::vector<std::string>& right)
{
	std::vector<int> row(right.size() + 1, 0);

	for (const std::string& letter : left)
	{
		int diagonal = 0;

		for (size_t i = 0; i < right.size(); ++i)
		{
			const int above = row[i + 1];
			row[i + 1] = letter == right[i] ? diagonal + 1 : std::max(above, row[i]);
			diagonal = above;
		}
	}

	return row.back();
}

float Closeness(const std::vector<std::string>& left, const std::vector<std::string>& right)
{
	const size_t shorter = std::min(left.size(), right.size());
	const size_t longer = std::max(left.size(), right.size());

	if (shorter < kLeastShared || longer > shorter * kMostLonger)
		return 0.0f;

	const int shared = SharedInOrder(left, right);

	if (shared < kLeastShared || shared < kCloseEnough * shorter)
		return 0.0f;

	return 2.0f * shared / static_cast<float>(shorter + longer) + static_cast<float>(shared) / shorter;
}

int ByCloseWords(const VoicePairing::Line& line, const std::vector<std::vector<std::string>>& theirs)
{
	const std::vector<std::string> mine = Letters(line.words);
	int best = kNone;
	float bestCloseness = 0.0f;

	for (size_t i = 0; i < theirs.size(); ++i)
	{
		const float closeness = Closeness(mine, theirs[i]);

		if (closeness <= bestCloseness)
			continue;

		best = static_cast<int>(i);
		bestCloseness = closeness;
	}

	return best;
}

int ByWords(const VoicePairing::Line& line, const Lines& theirs)
{
	if (line.words.empty())
		return kNone;

	const bool shout = Runes(line.words) <= kShoutRunes;
	int best = kNone;
	std::pair<bool, bool> bestRank;

	for (size_t i = 0; i < theirs.size(); ++i)
	{
		if (theirs[i].words != line.words)
			continue;

		const bool sameKind = SameKind(line, theirs[i]);

		if (shout && !sameKind)
			continue;

		const std::pair<bool, bool> rank(theirs[i].number != line.number, !sameKind);

		if (best != kNone && rank >= bestRank)
			continue;

		best = static_cast<int>(i);
		bestRank = rank;
	}

	return best;
}

int ByNumber(const VoicePairing::Line& line, const Lines& theirs)
{
	if (line.number.empty() || line.uses.matchup)
		return kNone;

	for (size_t i = 0; i < theirs.size(); ++i)
	{
		if (theirs[i].number == line.number && !theirs[i].uses.matchup && SameKind(line, theirs[i]))
			return static_cast<int>(i);
	}

	return kNone;
}

int BySituation(const VoicePairing::Line& line, const Lines& theirs, const std::vector<int>& times)
{
	if (line.uses.matchup)
		return kNone;

	const int length = Runes(line.words);
	int best = kNone;
	std::pair<int, int> bestRank;

	for (size_t i = 0; i < theirs.size(); ++i)
	{
		if (theirs[i].uses.matchup || !SameSituation(line, theirs[i]))
			continue;

		const std::pair<int, int> rank(times[i], std::abs(Runes(theirs[i].words) - length));

		if (best != kNone && rank >= bestRank)
			continue;

		best = static_cast<int>(i);
		bestRank = rank;
	}

	return best;
}

}

std::vector<int> VoicePairing::Match(const Lines& ours, const Lines& theirs)
{
	std::vector<int> found(ours.size(), kNone);
	std::vector<int> times(theirs.size(), 0);
	std::vector<std::vector<std::string>> letters;

	for (const Line& line : theirs)
		letters.push_back(Letters(line.words));

	for (size_t i = 0; i < ours.size(); ++i)
	{
		found[i] = ByWords(ours[i], theirs);

		if (found[i] == kNone)
			found[i] = ByCloseWords(ours[i], letters);

		if (found[i] == kNone)
			found[i] = ByNumber(ours[i], theirs);

		if (found[i] != kNone)
			++times[found[i]];
	}

	for (size_t i = 0; i < ours.size(); ++i)
	{
		if (found[i] != kNone)
			continue;

		found[i] = BySituation(ours[i], theirs, times);

		if (found[i] != kNone)
			++times[found[i]];
	}

	return found;
}
