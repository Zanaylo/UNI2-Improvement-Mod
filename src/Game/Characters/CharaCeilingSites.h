#pragma once

#include <cstddef>
#include <cstdint>

namespace CharaCeilingSites
{
	enum class Kind : uint8_t
	{
		Count,
		Address,
		End,
		Member,
		Indexed,
	};

	enum class Table : uint8_t
	{
		DataSets,
		Table170,
		Pairs,
		MissionCounts,
		MissionCategories,
		None,
	};

	constexpr int kTables = 5;
	constexpr size_t kLongestSite = 8;
	constexpr uint32_t kPreferredBase = 0x400000;
	constexpr int kStockCount = 39;

	struct Shape
	{
		uint32_t stockVa;
		uint32_t memberOffset;
		uint32_t head;
		uint32_t stride;
	};

	struct Site
	{
		uint32_t rva;
		uint8_t length;
		uint8_t stock[kLongestSite];
		Kind kind;
		uint8_t field;
		uint8_t width;
		Table table;
	};

	const Shape& ShapeOf(Table table);

	const Site* Sites();
	size_t SiteCount();
}
