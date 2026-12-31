#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/KnockedOut.h"
#include "Game/Rulesets/Rules/RoundEndRule.h"
#include "Hooks/GameHook.h"

namespace {

typedef int(__fastcall* CheckKnockoutFn)(void* chara, int playEffect);

constexpr int kStillStanding = 0;

GameHook<CheckKnockoutFn> g_checkHook("CheckKnockout");

RoundEndRule::Round CurrentRound()
{
	const char* const module = reinterpret_cast<const char*>(GetGameBaseAddress());

	return { FieldAt<int>(module, GameOffsets::kRoundResultPhase), FieldAt<int>(module, GameOffsets::kRoundResultHeld) };
}

// UNI2 holds the result for five frames, and the win count is not in the rollback state: the wait has to stay.
int __fastcall HookedCheckKnockout(void* chara, int playEffect)
{
	int& health = FieldAt<int>(chara, GameOffsets::kPlayerDataHp);

	if (health >= 0 || !RoundEndRule::IsDecided(CurrentRound()) || IsKnockedOut(chara))
		return g_checkHook.Original()(chara, playEffect);

	health = 0;
	return kStillStanding;
}

}

bool EngineRules::SetFirstKnockout(bool active)
{
	return g_checkHook.SwitchRva(GameOffsets::kFnCheckKnockout, &HookedCheckKnockout, active);
}
