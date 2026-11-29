#include "Overlay/Widgets/PalettePicks.h"

#include <algorithm>
#include <cstring>

namespace {

bool SameFile(const std::string& left, const std::string& right)
{
	return _stricmp(left.c_str(), right.c_str()) == 0;
}

}

void PalettePicks::Click(const std::vector<std::string>& order, int index, bool shift, bool ctrl)
{
	if (index < 0 || index >= static_cast<int>(order.size()))
		return;

	const bool anchored = m_anchor >= 0 && m_anchor < static_cast<int>(order.size());

	if (shift && anchored)
	{
		PickRange(order, m_anchor, index, ctrl);
		return;
	}

	if (ctrl)
		Toggle(order[index]);
	else
		m_files.assign(1, order[index]);

	m_anchor = index;
}

bool PalettePicks::Contains(const std::string& file) const
{
	return std::any_of(m_files.begin(), m_files.end(), [&file](const std::string& picked) { return SameFile(picked, file); });
}

void PalettePicks::Remove(const std::string& file)
{
	m_files.erase(std::remove_if(m_files.begin(), m_files.end(),
		[&file](const std::string& picked) { return SameFile(picked, file); }), m_files.end());
}

void PalettePicks::Clear()
{
	m_files.clear();
	m_anchor = -1;
}

void PalettePicks::Add(const std::string& file)
{
	if (!Contains(file))
		m_files.push_back(file);
}

void PalettePicks::Toggle(const std::string& file)
{
	if (Contains(file))
		Remove(file);
	else
		m_files.push_back(file);
}

void PalettePicks::PickRange(const std::vector<std::string>& order, int from, int to, bool keep)
{
	if (!keep)
		m_files.clear();

	const int first = (std::min)(from, to);
	const int last = (std::max)(from, to);

	for (int index = first; index <= last; ++index)
		Add(order[index]);
}
