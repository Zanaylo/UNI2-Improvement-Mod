#include "Game/Menus/GameWords.h"

#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"

#include <Windows.h>

#include <cstdint>

namespace {

using MenuWordLookUpFn = size_t(__fastcall*)(const char* text, const char** word);

const char* LookUp(const char* text, size_t* length)
{
	const uintptr_t address = CodeSignatures::Address(GameOffsets::kFnMenuWordLookUp);
	if (!IsAddressInGameModule(address))
		return nullptr;

	__try
	{
		const char* word = nullptr;
		*length = reinterpret_cast<MenuWordLookUpFn>(address)(text, &word);
		return word;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return nullptr;
	}
}

}

void GameWords::ToPlayerLanguage(const char* text, char* out, size_t size)
{
	Expand(text, &LookUp, out, size);
}
