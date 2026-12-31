#include "Game/Battle/BossStatus.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/BossRules.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Rulesets/EngineProfile.h"
#include "Hooks/GameHook.h"

#include <cstring>

namespace {

typedef void(__fastcall* ParametersFn)(void** parameters);

static_assert(GameOffsets::kStatusHealthRatio ==
	GameOffsets::kHpRecordFirstSegment + GameOffsets::kHpRecordSegments * sizeof(int32_t),
	"the health parts and their ratio are read in one piece");

struct Health
{
	int32_t parts[BossRules::kHealthParts];
	int32_t ratio[BossRules::kRatioParts];
};

GameHook<ParametersFn> g_hook("FighterParameters");
BossRules::Keeper g_keepers[BossRules::kSides];

bool Read(uint32_t record, BossRules::Status& out)
{
	Health health = {};

	if (!TryReadMemory(&out.attackRate, reinterpret_cast<const void*>(record + GameOffsets::kStatusAttackRate),
			sizeof(out.attackRate)) ||
		!TryReadMemory(&health, reinterpret_cast<const void*>(record + GameOffsets::kHpRecordFirstSegment),
			sizeof(health)))
	{
		return false;
	}

	memcpy(out.health, health.parts, sizeof(out.health));
	memcpy(out.ratio, health.ratio, sizeof(out.ratio));
	return true;
}

void Write(uint32_t record, const BossRules::Status& status)
{
	*reinterpret_cast<int32_t*>(record + GameOffsets::kStatusAttackRate) = status.attackRate;
	memcpy(reinterpret_cast<void*>(record + GameOffsets::kHpRecordFirstSegment), status.health, sizeof(status.health));
	memcpy(reinterpret_cast<void*>(record + GameOffsets::kStatusHealthRatio), status.ratio, sizeof(status.ratio));
}

void SettleGaugeLimit(void* fighter, uint32_t record, int side)
{
	const int32_t wanted = BossRules::GaugeLimit(EngineProfile::Active(), GameState::GetLoadedCharacter(side));
	int32_t& status = *reinterpret_cast<int32_t*>(record + GameOffsets::kStatusGaugeLimit);

	if (status == wanted)
		return;

	status = wanted;
	*reinterpret_cast<int32_t*>(static_cast<uint8_t*>(fighter) + GameOffsets::kCharaGaugeLimit) = wanted;
	LOG("BossStatus: player %d holds up to %d%% of gauge", side + 1, wanted / 100);
}

void Settle(void* fighter)
{
	const int side = MemoryMap::GetCharaSlotIndex(fighter);
	uint32_t record = 0;
	BossRules::Status current = {};

	if (side < 0 || side >= BossRules::kSides ||
		!MemoryMap::ReadStructDword(fighter, GameOffsets::kCharaStatusTable, record) || record == 0 ||
		!Read(record, current))
	{
		return;
	}

	SettleGaugeLimit(fighter, record, side);

	const bool boss = BossStatus::IsBoss(side);
	const BossRules::Status wanted = g_keepers[side].Wanted(record, current, boss);

	if (wanted == current)
		return;

	Write(record, wanted);
	LOG("BossStatus: player %d fights %s", side + 1, boss ? "as boss Hilda" : "with the normal values again");
}

void __fastcall Hooked(void** parameters)
{
	if (parameters != nullptr)
		Settle(*parameters);

	g_hook.Original()(parameters);
}

}

bool BossStatus::Install()
{
	return g_hook.InstallRva(GameOffsets::kFnFighterParameters, &Hooked);
}

bool BossStatus::IsBoss(int side)
{
	uint32_t extra = 0;
	const uintptr_t field = RvaToAddress(GameOffsets::kBattleCharaExtra) + side * GameOffsets::kBattleCharaSlotStride;

	return TryReadDword(reinterpret_cast<const void*>(field), extra) &&
		BossRules::IsBoss(EngineProfile::Active(), GameState::GetLoadedCharacter(side), extra);
}
