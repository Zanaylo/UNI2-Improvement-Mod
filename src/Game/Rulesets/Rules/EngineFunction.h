#pragma once

#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"

#include <cstdint>

namespace EngineFunction
{
	template <typename Fn>
	bool Find(Fn& function, uintptr_t rva)
	{
		const uintptr_t address = CodeSignatures::Address(rva);

		if (!IsAddressInGameModule(address))
			return false;

		function = reinterpret_cast<Fn>(address);
		return true;
	}
}
