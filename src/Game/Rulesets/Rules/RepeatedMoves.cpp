#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/RepeatedMovesRule.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__fastcall* ResolveHitFn)(void* hit, void* unused, void* defender, void* attacker);

struct UsedAttack
{
	uint32_t animation;
	uint32_t code;
};

struct UsedAttacks
{
	void* methods;
	UsedAttack* begin;
	UsedAttack* end;
};

GameHook<ResolveHitFn> g_resolveHitHook("ResolveHit");

UsedAttacks* FindUsedAttacks(const void* defender)
{
	uint8_t* block = FieldAt<uint8_t*>(defender, GameOffsets::kCharaParamBlock);

	if (block == nullptr)
	{
		const void* const owner = FieldAt<const void*>(defender, GameOffsets::kCharaOwner);
		block = owner == nullptr ? nullptr : FieldAt<uint8_t*>(owner, GameOffsets::kCharaParamBlock);
	}

	return block == nullptr ? nullptr : reinterpret_cast<UsedAttacks*>(block + GameOffsets::kParamUsedAttacks);
}

RepeatedMovesRule::Reaction FindReaction(int number)
{
	constexpr RepeatedMovesRule::Reaction kNone = { -1, -1 };

	const void* const container = *reinterpret_cast<const void* const*>(RvaToAddress(GameOffsets::kVectorTable));
	const void* const set = container == nullptr ? nullptr :
		FieldAt<const void*>(container, GameOffsets::kVectorSetAt);

	if (set == nullptr || number < 0)
		return kNone;

	const uint8_t* const begin = FieldAt<const uint8_t*>(set, GameOffsets::kVectorRecordsBeginAt);
	const uint8_t* const end = FieldAt<const uint8_t*>(set, GameOffsets::kVectorRecordsEndAt);

	if (static_cast<size_t>(number) >= static_cast<size_t>(end - begin) / GameOffsets::kVectorRecordStride)
		return kNone;

	const uint8_t* const record = begin + number * GameOffsets::kVectorRecordStride;

	return { FieldAt<int>(record, GameOffsets::kVectorOnCounter), FieldAt<int>(record, GameOffsets::kVectorOnRepeat) };
}

RepeatedMovesRule::Hit Describe(const void* hit)
{
	const void* const attack = FieldAt<const void*>(hit, 0);
	const size_t stance = FieldAt<uint32_t>(hit, GameOffsets::kHitStance);

	return {
		FieldAt<uint32_t>(attack, GameOffsets::kAttackFlags),
		FieldAt<int16_t>(attack, GameOffsets::kAttackReactions + stance * GameOffsets::kAttackReactionStride),
		FieldAt<int>(hit, GameOffsets::kHitCounter) != 0
	};
}

void __fastcall HookedResolveHit(void* hit, void* unused, void* defender, void* attacker)
{
	UsedAttacks* const used = FindUsedAttacks(defender);
	const ptrdiff_t before = used == nullptr ? 0 : used->end - used->begin;

	g_resolveHitHook.Original()(hit, unused, defender, attacker);

	if (used == nullptr || used->end - used->begin <= before)
		return;

	if (!RepeatedMovesRule::Counts(Describe(hit), FindReaction))
		--used->end;
}

}

bool EngineRules::SetRepeatedMoves(bool active)
{
	return g_resolveHitHook.SwitchRva(GameOffsets::kFnResolveHit, &HookedResolveHit, active);
}
