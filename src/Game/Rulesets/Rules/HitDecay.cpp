#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/HitDecayRule.h"
#include "Game/Rulesets/Rules/RegisterCall.h"
#include "Hooks/GameHook.h"

namespace {

typedef int(__cdecl* BoundCorrectFn)(void* machine);

GameHook<void*> g_correctHitHook("CorrectHit");
GameHook<BoundCorrectFn> g_boundCorrectHook("BoundCorrect");

void RefreshDecay(void* victim)
{
	FieldAt<int16_t>(victim, GameOffsets::kCharaComboValue) = static_cast<int16_t>(
		HitDecayRule::ComboValue(FieldAt<int16_t>(victim, GameOffsets::kCharaHitWeight)));
}

HitDecayRule::Attack Describe(void* attack)
{
	return {
		FieldAt<uint32_t>(attack, GameOffsets::kAttackFlags),
		FieldAt<uint8_t>(attack, GameOffsets::kAttackCorrection),
		FieldAt<uint8_t>(attack, GameOffsets::kAttackCorrectionKind) == GameOffsets::kAttackCorrectionMultiplies,
		FieldAt<uint8_t>(attack, GameOffsets::kAttackStarter)
	};
}

void* ComboOf(void* attacker)
{
	return reinterpret_cast<void*>(RvaToAddress(GameOffsets::kComboRecordBase +
		FieldAt<uint8_t>(attacker, GameOffsets::kCharaSideIndex) * GameOffsets::kComboRecordStride));
}

void __cdecl CorrectHit(void* victim, void* attacker, void* attack)
{
	void* const combo = ComboOf(attacker);
	const int before = FieldAt<int>(combo, GameOffsets::kComboViewValue);

	RegisterCall(g_correctHitHook.Original(), victim, attacker, attack);

	FieldAt<int>(combo, GameOffsets::kComboViewValue) = HitDecayRule::Next(before, Describe(attack),
		FieldAt<int>(combo, GameOffsets::kComboHitCount));
	RefreshDecay(victim);
}

// The compiler gave this function its own convention: ecx = victim, edx = attacker, [esp+4] = attack,
// and the caller cleans the stack.
__declspec(naked) void HookedCorrectHit()
{
	__asm
	{
		push dword ptr [esp + 4]
		push edx
		push ecx
		call CorrectHit
		add esp, 12
		ret
	}
}

int __cdecl HookedBoundCorrect(void* machine)
{
	const int result = g_boundCorrectHook.Original()(machine);
	const uintptr_t base = *reinterpret_cast<uintptr_t*>(RvaToAddress(GameOffsets::kCharaStackBase));
	const uintptr_t top = *reinterpret_cast<uintptr_t*>(RvaToAddress(GameOffsets::kCharaStackTop));

	if (top - base < GameOffsets::kCharaStackEntry)
		return result;

	void* const victim = *reinterpret_cast<void**>(top - GameOffsets::kCharaStackEntry);

	if (victim != nullptr)
		RefreshDecay(victim);

	return result;
}

}

bool EngineRules::SetHitDecay(bool active)
{
	const bool hits = g_correctHitHook.SwitchRva(GameOffsets::kFnCorrectHit, &HookedCorrectHit, active);
	const bool bounds = g_boundCorrectHook.SwitchRva(GameOffsets::kFnBoundCorrectCalc, &HookedBoundCorrect, active);

	return hits && bounds;
}
