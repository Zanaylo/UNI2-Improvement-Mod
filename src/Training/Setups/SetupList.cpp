#include "Training/Setups/SetupList.h"

#include <cctype>
#include <cstdlib>

namespace {

constexpr char kField = '\t';
constexpr char kGeneralTag[] = "general";
constexpr char kPairTag[] = "pair";
constexpr size_t kFieldCount = 6;

std::vector<std::string> SplitFields(const std::string& line)
{
	std::vector<std::string> fields(1);

	for (char c : line)
	{
		if (c == kField)
		{
			fields.emplace_back();
			continue;
		}

		fields.back().push_back(c);
	}

	return fields;
}

bool ReadScope(const std::string& tag, TrainingSetup::Scope& out)
{
	if (tag == kGeneralTag)
	{
		out = TrainingSetup::Scope::General;
		return true;
	}

	if (tag == kPairTag)
	{
		out = TrainingSetup::Scope::Pair;
		return true;
	}

	return false;
}

bool ReadEntry(const std::string& line, SetupList::Entry& out)
{
	const std::vector<std::string> fields = SplitFields(line);

	if (fields.size() != kFieldCount || fields[0].empty() || fields[5].empty())
		return false;

	if (!ReadScope(fields[1], out.scope))
		return false;

	out.name = fields[0];
	out.homeChara = atoi(fields[2].c_str());
	out.dummyChara = atoi(fields[3].c_str());
	out.created = fields[4];
	out.code = fields[5];
	return true;
}

}

std::string SetupList::Serialize(const std::vector<Entry>& entries)
{
	std::string text;

	for (const Entry& entry : entries)
	{
		text += CleanName(entry.name);
		text += kField;
		text += entry.scope == TrainingSetup::Scope::Pair ? kPairTag : kGeneralTag;
		text += kField;
		text += std::to_string(entry.homeChara);
		text += kField;
		text += std::to_string(entry.dummyChara);
		text += kField;
		text += entry.created;
		text += kField;
		text += entry.code;
		text += '\n';
	}

	return text;
}

std::vector<SetupList::Entry> SetupList::Parse(const std::string& text)
{
	std::vector<Entry> entries;
	std::string line;

	for (size_t at = 0; at <= text.size(); ++at)
	{
		const bool lineEnds = at == text.size() || text[at] == '\n';

		if (!lineEnds)
		{
			if (text[at] != '\r')
				line.push_back(text[at]);

			continue;
		}

		Entry entry;

		if (ReadEntry(line, entry))
			entries.push_back(entry);

		line.clear();
	}

	return entries;
}

std::string SetupList::CleanName(const std::string& name)
{
	std::string cleaned;
	bool pendingSpace = false;

	for (char c : name)
	{
		if (isspace(static_cast<unsigned char>(c)))
		{
			pendingSpace = !cleaned.empty();
			continue;
		}

		if (pendingSpace)
			cleaned.push_back(' ');

		pendingSpace = false;
		cleaned.push_back(c);
	}

	return cleaned;
}

bool SetupList::FitsPair(const Entry& entry, int homeChara, int dummyChara)
{
	if (entry.scope == TrainingSetup::Scope::General)
		return true;

	return entry.homeChara == homeChara && entry.dummyChara == dummyChara;
}
