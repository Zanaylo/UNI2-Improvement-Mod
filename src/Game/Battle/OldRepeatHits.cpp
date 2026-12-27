#include "Game/Battle/OldRepeatHits.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/OldRepeatHitsRule.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstddef>
#include <cstdint>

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

template <typename Value>
Value ReadAt(const void* object, size_t offset)
{
	return *reinterpret_cast<const Value*>(static_cast<const uint8_t*>(object) + offset);
}

UsedAttacks* FindUsedAttacks(const void* defender)
{
	uint8_t* block = ReadAt<uint8_t*>(defender, GameOffsets::kCharaParamBlock);

	if (block == nullptr)
	{
		const void* const owner = ReadAt<const void*>(defender, GameOffsets::kCharaOwner);
		block = owner == nullptr ? nullptr : ReadAt<uint8_t*>(owner, GameOffsets::kCharaParamBlock);
	}

	return block == nullptr ? nullptr : reinterpret_cast<UsedAttacks*>(block + GameOffsets::kParamUsedAttacks);
}

OldRepeatHitsRule::Reaction FindReaction(int number)
{
	constexpr OldRepeatHitsRule::Reaction kNone = { -1, -1 };

	const void* const container = *reinterpret_cast<const void* const*>(RvaToAddress(GameOffsets::kVectorTable));
	const void* const set = container == nullptr ? nullptr :
		ReadAt<const void*>(container, GameOffsets::kVectorSetAt);

	if (set == nullptr || number < 0)
		return kNone;

	const uint8_t* const begin = ReadAt<const uint8_t*>(set, GameOffsets::kVectorRecordsBeginAt);
	const uint8_t* const end = ReadAt<const uint8_t*>(set, GameOffsets::kVectorRecordsEndAt);

	if (static_cast<size_t>(number) >= static_cast<size_t>(end - begin) / GameOffsets::kVectorRecordStride)
		return kNone;

	const uint8_t* const record = begin + number * GameOffsets::kVectorRecordStride;

	return { ReadAt<int>(record, GameOffsets::kVectorOnCounter), ReadAt<int>(record, GameOffsets::kVectorOnRepeat) };
}

OldRepeatHitsRule::Hit Describe(const void* hit)
{
	const void* const attack = ReadAt<const void*>(hit, 0);
	const size_t stance = ReadAt<uint32_t>(hit, GameOffsets::kHitStance);

	return {
		ReadAt<uint32_t>(attack, GameOffsets::kAttackFlags),
		ReadAt<int16_t>(attack, GameOffsets::kAttackReactions + stance * GameOffsets::kAttackReactionStride),
		ReadAt<int>(hit, GameOffsets::kHitCounter) != 0
	};
}

void __fastcall HookedResolveHit(void* hit, void* unused, void* defender, void* attacker)
{
	UsedAttacks* const used = FindUsedAttacks(defender);
	const ptrdiff_t before = used == nullptr ? 0 : used->end - used->begin;

	g_resolveHitHook.Original()(hit, unused, defender, attacker);

	if (used == nullptr || used->end - used->begin <= before)
		return;

	if (!OldRepeatHitsRule::Counts(Describe(hit), FindReaction))
		--used->end;
}

}

void OldRepeatHits::SetOlderGame(bool olderGame)
{
	if (!olderGame && !g_resolveHitHook.IsLive())
		return;

	const bool applied = g_resolveHitHook.IsLive() ? g_resolveHitHook.SetEnabled(olderGame) :
		g_resolveHitHook.InstallRva(GameOffsets::kFnResolveHit, &HookedResolveHit);

	LOG("OldRepeatHits: %s, %s", olderGame ? "older game" : "UNI2", applied ? "applied" : "could not be applied");
}
