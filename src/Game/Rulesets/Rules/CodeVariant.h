#pragma once

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Rulesets/Rules/CodeVariantRule.h"

namespace CodeVariant
{
	template <size_t Size>
	bool Set(const char* name, uintptr_t rva, const CodeVariantRule::Variant<Size>& variant, bool olderGame)
	{
		const uintptr_t address = CodeSignatures::Address(rva);
		void* const site = reinterpret_cast<void*>(address);
		uint8_t live[Size] = {};

		if (!IsAddressInGameModule(address) || !TryReadMemory(live, site, Size) ||
			!CodeVariantRule::IsKnown(variant, live))
		{
			LOG("%s: the code at %x is not the one expected, left as it is", name, static_cast<unsigned>(rva));
			return !olderGame;
		}

		const uint8_t* const wanted = CodeVariantRule::BytesToWrite(variant, live, olderGame);

		return wanted == nullptr || WriteCodeBytes(site, wanted, Size);
	}
}
