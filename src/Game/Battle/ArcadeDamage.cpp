#include "Game/Battle/ArcadeDamage.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/ArcadeDamageRule.h"
#include "Game/Engine/GameOffsets.h"
#include "Hooks/GameHook.h"

#include <cstddef>
#include <cstdint>

namespace {

typedef void(__fastcall* CorrectDamageFn)(void* hit, void* unused, int* damage, char store);

GameHook<CorrectDamageFn> g_correctDamageHook("CorrectDamage");

template <typename Value>
Value ReadAt(const void* object, size_t offset)
{
	return *reinterpret_cast<const Value*>(static_cast<const uint8_t*>(object) + offset);
}

ArcadeDamageRule::Hit Describe(const void* hit)
{
	const uint32_t flags = ReadAt<uint32_t>(hit, GameOffsets::kDamageFlags);
	const void* const attacker = ReadAt<const void*>(hit, GameOffsets::kDamageAttacker);

	if (attacker == nullptr)
		return { flags, 0, 0 };

	const uint8_t side = ReadAt<uint8_t>(attacker, GameOffsets::kCharaSideIndex);
	const void* const combo = reinterpret_cast<const void*>(
		RvaToAddress(GameOffsets::kComboRecordBase + side * GameOffsets::kComboRecordStride));

	if (ReadAt<int>(combo, GameOffsets::kComboRecordValid) == 0)
		return { flags, 0, 0 };

	return { flags, ReadAt<int>(combo, GameOffsets::kComboHitCount), ReadAt<int>(combo, GameOffsets::kComboTimer) };
}

void __fastcall HookedCorrectDamage(void* hit, void* unused, int* damage, char store)
{
	*damage = ArcadeDamageRule::Scale(*damage, Describe(hit));
	g_correctDamageHook.Original()(hit, unused, damage, store);
}

}

void ArcadeDamage::SetActive(bool active)
{
	if (!active && !g_correctDamageHook.IsLive())
		return;

	const bool applied = g_correctDamageHook.IsLive() ? g_correctDamageHook.SetEnabled(active) :
		g_correctDamageHook.InstallRva(GameOffsets::kFnCorrectDamage, &HookedCorrectDamage);

	LOG("ArcadeDamage: %s, %s", active ? "on" : "off", applied ? "applied" : "could not be applied");
}
