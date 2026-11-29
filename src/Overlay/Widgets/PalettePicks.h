#pragma once

#include <string>
#include <vector>

class PalettePicks
{
public:
	void Click(const std::vector<std::string>& order, int index, bool shift, bool ctrl);

	bool Contains(const std::string& file) const;
	const std::vector<std::string>& Files() const { return m_files; }
	size_t Count() const { return m_files.size(); }

	void Remove(const std::string& file);
	void Clear();

private:
	void Add(const std::string& file);
	void Toggle(const std::string& file);
	void PickRange(const std::vector<std::string>& order, int from, int to, bool keep);

	std::vector<std::string> m_files;
	int m_anchor = -1;
};
