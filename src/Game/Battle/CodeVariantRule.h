#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace CodeVariantRule
{
	template <size_t Size>
	struct Variant
	{
		static constexpr size_t kSize = Size;

		uint8_t stock[Size];
		uint8_t older[Size];
	};

	template <size_t Size>
	bool IsStock(const Variant<Size>& variant, const uint8_t* live)
	{
		return memcmp(live, variant.stock, Size) == 0;
	}

	template <size_t Size>
	bool IsOlder(const Variant<Size>& variant, const uint8_t* live)
	{
		return memcmp(live, variant.older, Size) == 0;
	}

	template <size_t Size>
	bool IsKnown(const Variant<Size>& variant, const uint8_t* live)
	{
		return IsStock(variant, live) || IsOlder(variant, live);
	}

	template <size_t Size>
	const uint8_t* BytesToWrite(const Variant<Size>& variant, const uint8_t* live, bool olderGame)
	{
		if (olderGame && IsStock(variant, live))
			return variant.older;

		if (!olderGame && IsOlder(variant, live))
			return variant.stock;

		return nullptr;
	}
}
