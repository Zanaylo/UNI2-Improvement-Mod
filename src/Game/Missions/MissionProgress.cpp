#include "Game/Missions/MissionProgress.h"

#include <cstdlib>

namespace {

constexpr char kSeparator = '\t';
constexpr long kHighestValue = 0xff;

bool ParseValue(const std::string& text, uint8_t& outValue)
{
	if (text.empty())
		return false;

	char* end = nullptr;
	const long value = strtol(text.c_str(), &end, 10);

	if (end == nullptr || *end != '\0' || value < 0 || value > kHighestValue)
		return false;

	outValue = static_cast<uint8_t>(value);
	return true;
}

bool ParseLine(std::string line, std::string& outAddon, std::string& outId, uint8_t& outValue)
{
	if (!line.empty() && line.back() == '\r')
		line.pop_back();

	const size_t first = line.find(kSeparator);
	const size_t second = first == std::string::npos ? std::string::npos : line.find(kSeparator, first + 1);

	if (second == std::string::npos || first == 0 || second == first + 1)
		return false;

	outAddon = line.substr(0, first);
	outId = line.substr(first + 1, second - first - 1);
	return ParseValue(line.substr(second + 1), outValue);
}

}

void MissionProgress::Parse(const std::string& text)
{
	m_values.clear();

	size_t from = 0;

	while (from < text.size())
	{
		const size_t end = text.find('\n', from);
		const std::string line = text.substr(from, end == std::string::npos ? std::string::npos : end - from);
		from = end == std::string::npos ? text.size() : end + 1;

		std::string addon;
		std::string id;
		uint8_t value = 0;

		if (ParseLine(line, addon, id, value) && value != 0)
			m_values[{ addon, id }] = value;
	}
}

std::string MissionProgress::Compose() const
{
	std::string out;

	for (const auto& entry : m_values)
	{
		out += entry.first.first + kSeparator + entry.first.second + kSeparator
			+ std::to_string(entry.second) + "\n";
	}

	return out;
}

uint8_t MissionProgress::Get(const std::string& addon, const std::string& id) const
{
	const auto found = m_values.find({ addon, id });
	return found == m_values.end() ? 0 : found->second;
}

bool MissionProgress::Set(const std::string& addon, const std::string& id, uint8_t value)
{
	if (Get(addon, id) == value)
		return false;

	if (value == 0)
	{
		m_values.erase({ addon, id });
		return true;
	}

	m_values[{ addon, id }] = value;
	return true;
}
