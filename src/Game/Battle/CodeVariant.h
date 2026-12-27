#pragma once

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/CodeVariantRule.h"
#include "Game/Engine/CodeSignatures.h"

namespace CodeVariant
{
	template <size_t Size>
	void SetOlderGame(const char* name, uintptr_t rva, const CodeVariantRule::Variant<Size>& variant, bool olderGame)
	{
		const uintptr_t address = CodeSignatures::Address(rva);

		if (!IsAddressInGameModule(address))
		{
			LOG("%s: the code was not found", name);
			return;
		}

		uint8_t live[Size] = {};
		void* const site = reinterpret_cast<void*>(address);

		if (!TryReadMemory(live, site, Size) || !CodeVariantRule::IsKnown(variant, live))
		{
			LOG("%s: the code is not the one expected, left as it is", name);
			return;
		}

		const uint8_t* const wanted = CodeVariantRule::BytesToWrite(variant, live, olderGame);

		if (wanted == nullptr)
			return;

		const bool written = WriteCodeBytes(site, wanted, Size);

		LOG("%s: %s, %s", name, olderGame ? "older game" : "UNI2", written ? "applied" : "could not be written");
	}
}
