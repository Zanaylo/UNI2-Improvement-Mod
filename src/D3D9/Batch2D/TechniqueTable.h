#pragma once

#include <cstddef>
#include <cstdint>

namespace Batch2D
{
	class TechniqueTable
	{
	public:
		using NameFn = bool (*)(const void* effect, const void* technique, char* name, size_t capacity);

		static constexpr uint16_t kNone = 0;
		static constexpr int kMostTechniques = 96;

		TechniqueTable(const char* noneName, NameFn name);

		uint16_t IndexOf(const void* effect, const void* technique);
		const char* NameOf(uint16_t index) const;

	private:
		struct Entry
		{
			const void* effect;
			const void* technique;
			char name[48];
		};

		NameFn m_name;
		Entry m_entries[kMostTechniques] = {};
		int m_count = 1;
	};
}
