#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace DrawKinds
{
	template <typename Key>
	struct Tally
	{
		Key key;
		uint32_t count;
		uint32_t primitives;
		uint32_t ticks;
		uint32_t lastTick;
	};

	template <typename Key>
	class Kinds
	{
		static_assert(std::is_trivially_copyable_v<Key>, "kinds compare their keys byte by byte");

	public:
		static constexpr int kMostKinds = 256;

		bool Add(const Key& key, uint32_t primitives)
		{
			Tally<Key>* kind = std::find_if(m_kinds, m_kinds + m_count, [&key](const Tally<Key>& tally) {
				return memcmp(&tally.key, &key, sizeof(key)) == 0;
			});

			if (kind == m_kinds + m_count)
			{
				if (m_count >= kMostKinds)
				{
					++m_dropped;
					return false;
				}

				*kind = {};
				kind->key = key;
				++m_count;
			}

			++kind->count;
			kind->primitives += primitives;
			kind->ticks += kind->lastTick == m_tick + 1 ? 0 : 1;
			kind->lastTick = m_tick + 1;
			return true;
		}

		void CloseTick()
		{
			++m_tick;
		}

		void Reset()
		{
			m_count = 0;
			m_tick = 0;
			m_dropped = 0;
		}

		void SortByCount()
		{
			std::stable_sort(m_kinds, m_kinds + m_count, [](const Tally<Key>& a, const Tally<Key>& b) {
				return a.count > b.count;
			});
		}

		int Count() const { return m_count; }
		const Tally<Key>& At(int index) const { return m_kinds[index]; }
		uint32_t Ticks() const { return m_tick; }
		uint32_t Dropped() const { return m_dropped; }

	private:
		Tally<Key> m_kinds[kMostKinds] = {};
		int m_count = 0;
		uint32_t m_tick = 0;
		uint32_t m_dropped = 0;
	};
}
