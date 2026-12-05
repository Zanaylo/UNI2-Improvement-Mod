#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>

class MissionProgress
{
public:
	void Parse(const std::string& text);
	std::string Compose() const;

	uint8_t Get(const std::string& addon, const std::string& id) const;
	bool Set(const std::string& addon, const std::string& id, uint8_t value);

private:
	std::map<std::pair<std::string, std::string>, uint8_t> m_values;
};
