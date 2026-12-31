#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/GuaranteedDamageRule.h"
#include "Hooks/GameHook.h"

namespace {

typedef int(__fastcall* GuaranteedDamageFn)(void* hit, void* unused, int damage);

GameHook<GuaranteedDamageFn> g_guaranteedDamageHook("GuaranteedDamage");

int __fastcall HookedGuaranteedDamage(void* hit, void*, int damage)
{
	const void* const attacker = FieldAt<const void*>(hit, GameOffsets::kDamageAttacker);
	const void* const owner = FieldAt<const void*>(attacker, GameOffsets::kCharaOwner);

	return GuaranteedDamageRule::Of(damage, FieldAt<int>(hit, GameOffsets::kDamageMinimumPercent),
		FieldAt<uint8_t>(owner != nullptr ? owner : attacker, GameOffsets::kCharaHoseiMin));
}

}

bool EngineRules::SetGuaranteedDamage(bool active)
{
	return g_guaranteedDamageHook.SwitchRva(GameOffsets::kFnMinGuaranteedDamage, &HookedGuaranteedDamage, active);
}
