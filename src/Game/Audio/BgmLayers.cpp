#include "Game/Audio/BgmLayers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace {

constexpr const char* kHeader = "[BGM_";
constexpr const char* kFileKey = "file";
constexpr const char* kIsLoopKey = "isloop";
constexpr const char* kLoopPosKey = "looppos";
constexpr const char* kVolumeKey = "volume";
constexpr const char* kNoRecordingKey = "norecording";
constexpr const char* kNumberKey = "num";
constexpr const char* kComment = "//";
constexpr const char* kLineEnd = "\r\n";
constexpr const char* kBlanks = " \t\r\n";
constexpr int kDefaultVolume = 10000;
constexpr double kLoopEpsilon = 1e-6;

using Taken = std::map<int, std::string>;
using Fields = std::map<std::string, std::string>;

struct Line
{
	size_t start;
	size_t end;
	std::string text;
};

struct Span
{
	int slot;
	size_t start;
	size_t contentEnd;
	size_t end;
	std::string file;
	std::string text;
};

struct GameOverride
{
	int layer;
	std::string text;
};

std::string Trimmed(const std::string& text)
{
	const size_t first = text.find_first_not_of(kBlanks);

	if (first == std::string::npos)
		return std::string();

	return text.substr(first, text.find_last_not_of(kBlanks) - first + 1);
}

std::string Lowered(const std::string& text)
{
	std::string lowered = text;
	std::transform(lowered.begin(), lowered.end(), lowered.begin(),
		[](char letter) { return static_cast<char>(tolower(static_cast<unsigned char>(letter))); });

	return lowered;
}

std::string StripComment(const std::string& line)
{
	const size_t comment = line.find(kComment);

	return comment == std::string::npos ? line : line.substr(0, comment);
}

size_t BomOffset(const std::string& text)
{
	if (text.size() >= 3 &&
		static_cast<unsigned char>(text[0]) == 0xEF &&
		static_cast<unsigned char>(text[1]) == 0xBB &&
		static_cast<unsigned char>(text[2]) == 0xBF)
	{
		return 3;
	}

	return 0;
}

std::vector<Line> Lines(const std::string& text)
{
	std::vector<Line> lines;

	for (size_t at = BomOffset(text); at < text.size();)
	{
		const size_t newline = text.find('\n', at);
		const size_t end = newline == std::string::npos ? text.size() : newline + 1;

		lines.push_back({ at, end, text.substr(at, end - at) });
		at = end;
	}

	return lines;
}

bool HeaderSlot(const std::string& line, int& slot)
{
	const std::string trimmed = Trimmed(StripComment(line));
	const size_t length = strlen(kHeader);

	if (trimmed.size() <= length + 1 || _strnicmp(trimmed.c_str(), kHeader, length) != 0 ||
		trimmed.back() != ']')
	{
		return false;
	}

	const size_t close = trimmed.size() - 1;

	for (size_t i = length; i < close; ++i)
	{
		if (isdigit(static_cast<unsigned char>(trimmed[i])) == 0)
			return false;
	}

	slot = atoi(trimmed.c_str() + length);
	return true;
}

bool IsAnyHeader(const std::string& line)
{
	const std::string trimmed = Trimmed(StripComment(line));

	return !trimmed.empty() && trimmed.front() == '[';
}

bool KeyValue(const std::string& line, std::string& key, std::string& value)
{
	const std::string clean = StripComment(line);
	const size_t equals = clean.find('=');

	if (equals == std::string::npos)
		return false;

	key = Lowered(Trimmed(clean.substr(0, equals)));

	if (key.empty())
		return false;

	value = Trimmed(clean.substr(equals + 1));
	return true;
}

std::string FileOf(const std::vector<Line>& lines, size_t first, size_t last)
{
	for (size_t i = first; i < last; ++i)
	{
		std::string key;
		std::string value;

		if (KeyValue(lines[i].text, key, value) && key == kFileKey)
			return value;
	}

	return std::string();
}

Fields ParseFields(const std::string& sectionText)
{
	Fields fields;
	const std::vector<Line> lines = Lines(sectionText);

	for (size_t i = 1; i < lines.size(); ++i)
	{
		std::string key;
		std::string value;

		if (KeyValue(lines[i].text, key, value))
			fields[key] = value;
	}

	return fields;
}

std::string FieldValue(const Fields& fields, const std::string& key)
{
	const Fields::const_iterator found = fields.find(key);

	return found == fields.end() ? std::string() : found->second;
}

int ParseInt(const std::string& value, int fallback)
{
	return value.empty() ? fallback : atoi(value.c_str());
}

double ParseDouble(const std::string& value)
{
	return value.empty() ? 0.0 : strtod(value.c_str(), nullptr);
}

bool SameField(const std::string& key, const std::string& a, const std::string& b)
{
	if (key == kIsLoopKey)
		return (ParseInt(a, 0) != 0) == (ParseInt(b, 0) != 0);

	if (key == kLoopPosKey)
		return std::fabs(ParseDouble(a) - ParseDouble(b)) <= kLoopEpsilon;

	if (key == kVolumeKey)
		return ParseInt(a, kDefaultVolume) == ParseInt(b, kDefaultVolume);

	if (key == kNoRecordingKey)
		return ParseInt(a, 0) == ParseInt(b, 0);

	return Lowered(a) == Lowered(b);
}

bool SameSettings(const std::string& aText, const std::string& bText)
{
	const Fields a = ParseFields(aText);
	const Fields b = ParseFields(bText);

	std::set<std::string> keys;

	for (const Fields::value_type& entry : a)
		keys.insert(entry.first);

	for (const Fields::value_type& entry : b)
		keys.insert(entry.first);

	for (const std::string& key : keys)
	{
		if (!SameField(key, FieldValue(a, key), FieldValue(b, key)))
			return false;
	}

	return true;
}

bool IsCommentOrBlank(const std::string& line)
{
	return Trimmed(StripComment(line)).empty();
}

std::vector<Span> ParseSpans(const std::string& table)
{
	const std::vector<Line> lines = Lines(table);
	std::vector<Span> spans;

	for (size_t i = 0; i < lines.size(); ++i)
	{
		int slot = 0;

		if (!HeaderSlot(lines[i].text, slot))
			continue;

		size_t last = i + 1;

		while (last < lines.size() && !IsAnyHeader(lines[last].text))
			++last;

		size_t bodyLast = last;

		while (bodyLast > i + 1 && IsCommentOrBlank(lines[bodyLast - 1].text))
			--bodyLast;

		const size_t end = last < lines.size() ? lines[last].start : table.size();
		const size_t contentEnd = lines[bodyLast - 1].end;

		spans.push_back({ slot, lines[i].start, contentEnd, end, FileOf(lines, i + 1, bodyLast),
			table.substr(lines[i].start, contentEnd - lines[i].start) });
		i = last - 1;
	}

	return spans;
}

std::string Lined(const std::string& text)
{
	if (text.empty() || text.back() == '\n')
		return text;

	return text + kLineEnd;
}

std::string WithSlot(const std::string& section, int slot)
{
	const size_t open = section.find('[');
	const size_t close = open == std::string::npos ? open : section.find(']', open);

	if (close == std::string::npos)
		return section;

	char header[24] = {};
	sprintf_s(header, "[BGM_%03d]", slot);

	return section.substr(0, open) + header + section.substr(close + 1);
}

bool InGameRange(int slot)
{
	return slot >= 0 && slot < BgmLayers::kFirstPackSlot;
}

bool InPackRange(int slot, int lastPackSlot)
{
	return slot >= BgmLayers::kFirstPackSlot && slot <= lastPackSlot;
}

int FirstFree(const Taken& taken, int lastPackSlot)
{
	for (int slot = BgmLayers::kFirstPackSlot; slot <= lastPackSlot; ++slot)
	{
		if (taken.count(slot) == 0)
			return slot;
	}

	return BgmLayers::kNoSlot;
}

Taken TakenBy(const std::string& table)
{
	Taken taken;

	for (const BgmLayers::Section& section : BgmLayers::Sections(table))
		taken[section.slot] = Lowered(section.file);

	return taken;
}

std::map<int, Span> GameSlotMap(const std::vector<Span>& spans)
{
	std::map<int, Span> slots;

	for (const Span& span : spans)
	{
		if (InGameRange(span.slot) && !span.file.empty())
			slots[span.slot] = span;
	}

	return slots;
}

std::map<int, GameOverride> CollectGameOverrides(const std::map<int, Span>& baseSlots,
	const std::vector<BgmLayers::Layer>& layersTopDown, std::vector<BgmLayers::Placed>& placed)
{
	std::map<int, GameOverride> overrides;

	for (size_t layer = 0; layer < layersTopDown.size(); ++layer)
	{
		const int index = static_cast<int>(layer);
		const std::map<int, Span> theirs = GameSlotMap(ParseSpans(layersTopDown[layer].table));

		for (const std::pair<const int, Span>& entry : theirs)
		{
			const int slot = entry.first;

			if (overrides.count(slot) != 0)
				continue;

			const std::map<int, Span>::const_iterator vanilla = baseSlots.find(slot);

			if (vanilla != baseSlots.end() && SameSettings(vanilla->second.text, entry.second.text))
				continue;

			overrides[slot] = { index, entry.second.text };
			placed.push_back({ index, slot, slot });
		}
	}

	return overrides;
}

std::string ApplyGameOverrides(const std::string& base, const std::vector<Span>& baseSpans,
	const std::map<int, Span>& baseSlots, const std::map<int, GameOverride>& overrides)
{
	if (overrides.empty())
		return base;

	std::map<int, GameOverride> additions;

	for (const std::pair<const int, GameOverride>& entry : overrides)
	{
		if (baseSlots.count(entry.first) == 0)
			additions.insert(entry);
	}

	std::string out;
	out.reserve(base.size());

	std::set<int> applied;
	size_t cursor = 0;
	size_t lastGameEnd = 0;
	bool sawGameSpan = false;
	std::map<int, GameOverride>::const_iterator nextAdd = additions.begin();

	auto flushBefore = [&](int limitSlot, size_t fallbackPos)
	{
		if (nextAdd == additions.end() || nextAdd->first >= limitSlot)
			return;

		const size_t insertAt = sawGameSpan && lastGameEnd >= cursor ? lastGameEnd : fallbackPos;
		out.append(base, cursor, insertAt - cursor);
		cursor = insertAt;

		while (nextAdd != additions.end() && nextAdd->first < limitSlot)
		{
			if (!out.empty())
				out = Lined(out) + kLineEnd;

			out += Lined(nextAdd->second.text);
			++nextAdd;
		}
	};

	for (const Span& span : baseSpans)
	{
		if (InGameRange(span.slot))
			flushBefore(span.slot, span.start);

		const std::map<int, GameOverride>::const_iterator found = overrides.find(span.slot);

		if (found != overrides.end())
		{
			out.append(base, cursor, span.start - cursor);

			if (applied.insert(span.slot).second)
				out += Lined(found->second.text);

			cursor = span.contentEnd;
		}

		if (InGameRange(span.slot))
		{
			lastGameEnd = span.contentEnd;
			sawGameSpan = true;
		}
	}

	flushBefore(BgmLayers::kFirstPackSlot, base.size());
	out.append(base, cursor, base.size() - cursor);
	return out;
}

std::vector<BgmLayers::Section> PackSections(const std::string& table, int lastPackSlot)
{
	std::vector<BgmLayers::Section> sections = BgmLayers::Sections(table);

	sections.erase(std::remove_if(sections.begin(), sections.end(),
		[lastPackSlot](const BgmLayers::Section& section)
		{
			return !InPackRange(section.slot, lastPackSlot) || section.file.empty();
		}),
		sections.end());

	return sections;
}

std::string Settle(const std::vector<BgmLayers::Section>& sections, int layer, Taken& taken,
	std::vector<BgmLayers::Placed>& placed, std::vector<BgmLayers::Section>& clashing)
{
	std::string added;

	for (const BgmLayers::Section& section : sections)
	{
		const Taken::const_iterator held = taken.find(section.slot);

		if (held != taken.end() && held->second != Lowered(section.file))
		{
			clashing.push_back(section);
			continue;
		}

		if (held == taken.end())
		{
			taken[section.slot] = Lowered(section.file);
			added += Lined(section.text) + kLineEnd;
		}

		placed.push_back({ layer, section.slot, section.slot });
	}

	return added;
}

std::string Relocate(const std::vector<BgmLayers::Section>& clashing, int layer, int lastPackSlot, Taken& taken,
	std::vector<BgmLayers::Placed>& placed)
{
	std::string added;

	for (const BgmLayers::Section& section : clashing)
	{
		const int free = FirstFree(taken, lastPackSlot);
		placed.push_back({ layer, section.slot, free });

		if (free == BgmLayers::kNoSlot)
			continue;

		taken[free] = Lowered(section.file);
		added += Lined(WithSlot(section.text, free)) + kLineEnd;
	}

	return added;
}

}

std::vector<BgmLayers::Section> BgmLayers::Sections(const std::string& table)
{
	const std::vector<Span> spans = ParseSpans(table);
	std::vector<Section> sections;
	sections.reserve(spans.size());

	for (const Span& span : spans)
		sections.push_back({ span.slot, span.file, span.text });

	return sections;
}

std::vector<BgmLayers::Entry> BgmLayers::Entries(const std::string& table)
{
	const std::vector<Span> spans = ParseSpans(table);
	std::vector<Entry> entries;
	entries.reserve(spans.size());

	for (const Span& span : spans)
	{
		if (span.file.empty())
			continue;

		const Fields fields = ParseFields(span.text);
		entries.push_back({
			span.slot,
			span.file,
			ParseInt(FieldValue(fields, kIsLoopKey), 0) != 0,
			ParseDouble(FieldValue(fields, kLoopPosKey)),
			ParseInt(FieldValue(fields, kVolumeKey), kDefaultVolume),
			ParseInt(FieldValue(fields, kNoRecordingKey), 0),
		});
	}

	return entries;
}

std::string BgmLayers::MergeGameSlots(const std::string& base, const std::string& overlay)
{
	const std::vector<Span> baseSpans = ParseSpans(base);
	const std::map<int, Span> baseSlots = GameSlotMap(baseSpans);

	std::vector<Placed> ignored;
	const std::map<int, GameOverride> overrides = CollectGameOverrides(baseSlots,
		{ { std::string(), overlay } }, ignored);

	return ApplyGameOverrides(base, baseSpans, baseSlots, overrides);
}

BgmLayers::Composed BgmLayers::Compose(const std::string& base, const std::vector<Layer>& layersTopDown,
	int lastPackSlot)
{
	Composed composed;

	const std::vector<Span> baseSpans = ParseSpans(base);
	const std::map<int, Span> baseSlots = GameSlotMap(baseSpans);
	const std::map<int, GameOverride> gameOverrides = CollectGameOverrides(baseSlots, layersTopDown, composed.placed);

	composed.table = Lined(ApplyGameOverrides(base, baseSpans, baseSlots, gameOverrides));

	Taken taken = TakenBy(composed.table);

	for (size_t layer = 0; layer < layersTopDown.size(); ++layer)
	{
		const int index = static_cast<int>(layer);
		std::vector<Section> clashing;

		std::string added = Settle(PackSections(layersTopDown[layer].table, lastPackSlot), index, taken,
			composed.placed, clashing);
		added += Relocate(clashing, index, lastPackSlot, taken, composed.placed);

		if (added.empty())
			continue;

		composed.table += std::string(kLineEnd) + kComment + " " + layersTopDown[layer].name + kLineEnd + added;
	}

	return composed;
}

int BgmLayers::PlacedNumber(const std::vector<Placed>& placed, int layer, int number)
{
	if (number < kFirstPackSlot)
		return number;

	const auto found = std::find_if(placed.begin(), placed.end(),
		[layer, number](const Placed& one) { return one.layer == layer && one.from == number; });

	return found == placed.end() ? number : found->to;
}

std::string BgmLayers::Renumbered(const std::string& record, int number)
{
	const std::string line = std::string(kNumberKey) + " = " + std::to_string(number);

	for (const Line& existing : Lines(record))
	{
		std::string key;
		std::string value;

		if (!KeyValue(existing.text, key, value) || key != kNumberKey)
			continue;

		const size_t content = existing.text.find_last_not_of(kBlanks);
		const std::string ending = existing.text.substr(content == std::string::npos ? 0 : content + 1);

		return record.substr(0, existing.start) + line + ending + record.substr(existing.end);
	}

	return line + kLineEnd + record;
}
