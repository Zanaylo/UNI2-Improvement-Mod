#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/DamageScaleRule.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__fastcall* CorrectDamageFn)(void* hit, void* unused, int* damage, char store);

GameHook<CorrectDamageFn> g_correctDamageHook("CorrectDamage");

DamageScaleRule::Hit Describe(const void* hit)
{
	const uint32_t flags = FieldAt<uint32_t>(hit, GameOffsets::kDamageFlags);
	const void* const attacker = FieldAt<const void*>(hit, GameOffsets::kDamageAttacker);

	if (attacker == nullptr)
		return { flags, 0, 0 };

	const uint8_t side = FieldAt<uint8_t>(attacker, GameOffsets::kCharaSideIndex);
	const void* const combo = reinterpret_cast<const void*>(
		RvaToAddress(GameOffsets::kComboRecordBase + side * GameOffsets::kComboRecordStride));

	if (FieldAt<int>(combo, GameOffsets::kComboRecordValid) == 0)
		return { flags, 0, 0 };

	return { flags, FieldAt<int>(combo, GameOffsets::kComboHitCount), FieldAt<int>(combo, GameOffsets::kComboTimer) };
}

void __fastcall HookedCorrectDamage(void* hit, void* unused, int* damage, char store)
{
	const DamageScaleRule::Hit described = Describe(hit);

	// UNI2 lowers a repeated move by half of ATHH and keeps that in the combo; the arcade has no such rule.
	FieldAt<int>(hit, GameOffsets::kDamageRepeatPercent) = 0;

	*damage = DamageScaleRule::ScaleByHits(*damage, described);
	g_correctDamageHook.Original()(hit, unused, damage, store);
	*damage = DamageScaleRule::ScaleByTime(*damage, described);
}

}

bool EngineRules::SetDamageScale(bool active)
{
	return g_correctDamageHook.SwitchRva(GameOffsets::kFnCorrectDamage, &HookedCorrectDamage, active);
}
