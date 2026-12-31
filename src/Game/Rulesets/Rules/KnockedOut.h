#pragma once

#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/FieldAt.h"

inline bool IsKnockedOut(const void* chara)
{
	const void* params = FieldAt<const void*>(chara, GameOffsets::kCharaParamBlock);

	if (params == nullptr)
	{
		const void* const owner = FieldAt<const void*>(chara, GameOffsets::kCharaOwner);
		params = owner == nullptr ? nullptr : FieldAt<const void*>(owner, GameOffsets::kCharaParamBlock);
	}

	return params != nullptr && FieldAt<int>(params, GameOffsets::kParamKnockedOut) != 0;
}
