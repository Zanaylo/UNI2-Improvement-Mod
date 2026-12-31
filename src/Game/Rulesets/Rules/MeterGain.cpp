#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/MeterGainRule.h"
#include "Hooks/GameHook.h"

#include <cstring>

namespace {

typedef uint32_t(__fastcall* GainMeterFn)(void* hit, void* unused, void* defender, void* attacker);
typedef void*(__thiscall* StatusFn)(void* fighter);

struct Gain
{
	int onHit;
	int onBlock;
};

GameHook<GainMeterFn> g_gainMeterHook("GainMeter");

void* StatusOf(void* fighter)
{
	void* const* const methods = FieldAt<void* const*>(fighter, 0);
	return reinterpret_cast<StatusFn>(methods[GameOffsets::kCharaMethodStatus])(fighter);
}

class AttackerShare
{
public:
	AttackerShare(void* status, int percent)
		: m_status(percent == MeterGainRule::kPercent ? nullptr : status)
	{
		if (m_status == nullptr)
			return;

		for (int i = 0; i < GameOffsets::kStatusMeterActions; ++i)
		{
			m_before[i] = At(i);
			At(i) = { percent, percent };
		}
	}

	~AttackerShare()
	{
		if (m_status == nullptr)
			return;

		for (int i = 0; i < GameOffsets::kStatusMeterActions; ++i)
			At(i) = m_before[i];
	}

	AttackerShare(const AttackerShare&) = delete;
	AttackerShare& operator=(const AttackerShare&) = delete;

private:
	Gain& At(int action) const
	{
		return FieldAt<Gain>(m_status, GameOffsets::kStatusMeterByAction +
			action * GameOffsets::kStatusMeterActionStride);
	}

	void* m_status;
	Gain m_before[GameOffsets::kStatusMeterActions];
};

// UNI2 turns damage into meter. Up to [st] every attack carries its own meter value, so the game is handed
// a copy of the attack with that value where it looks for the damage.
uint32_t __fastcall HookedGainMeter(void* hit, void* unused, void* defender, void* attacker)
{
	void*& attack = FieldAt<void*>(hit, 0);
	int& dealt = FieldAt<int>(hit, GameOffsets::kHitDamageDealt);
	void* const realAttack = attack;
	const int realDealt = dealt;

	alignas(4) uint8_t copy[GameOffsets::kAttackHeaderBytes];
	memcpy(copy, realAttack, sizeof(copy));

	const int16_t meter = FieldAt<int16_t>(copy, GameOffsets::kAttackMeter);
	FieldAt<int16_t>(copy, GameOffsets::kAttackDamage) = meter;
	attack = copy;
	dealt = meter;

	uint32_t result = 0;
	{
		void* const status = StatusOf(attacker);
		const AttackerShare share(status, status == nullptr ? MeterGainRule::kPercent :
			MeterGainRule::AttackerPercent(FieldAt<uint32_t>(copy, GameOffsets::kAttackFlags),
				FieldAt<int>(status, GameOffsets::kStatusSwingMeter)));

		result = g_gainMeterHook.Original()(hit, unused, defender, attacker);
	}

	attack = realAttack;
	dealt = realDealt;
	return result;
}

}

bool EngineRules::SetMeterGain(bool active)
{
	return g_gainMeterHook.SwitchRva(GameOffsets::kFnGainMeter, &HookedGainMeter, active);
}
