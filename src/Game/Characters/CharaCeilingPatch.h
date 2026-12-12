#pragma once

#include "Game/Characters/CharaCeilingSites.h"

#include <cstddef>
#include <cstdint>

namespace CharaCeilingPatch
{
	struct Bases
	{
		uint32_t image;
		uint32_t tables[CharaCeilingSites::kTables];
	};

	bool Matches(const CharaCeilingSites::Site& site, const uint8_t* live, uint32_t imageBase);

	bool Build(const CharaCeilingSites::Site& site, const Bases& bases, int count, uint8_t* out);

	size_t TableBytes(CharaCeilingSites::Table table, int count);
}
