#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/CodeRuleBytes.h"
#include "Game/Rulesets/Rules/CodeVariant.h"
#include "Game/Rulesets/Rules/EngineFunction.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__fastcall* FinishTurnFn)(void* chara);
typedef int(__fastcall* QueryFn)(void* chara);
typedef int(__fastcall* StepFn)(void* chara, bool flag);

constexpr bool kWithWalls = false;
constexpr bool kPushOnly = true;
constexpr bool kAfterMoving = true;

struct Engine
{
	QueryFn canAct;
	QueryFn canCancel;
	StepFn readCommands;
	StepFn commitMove;
};

GameHook<FinishTurnFn> g_finishTurnHook("FinishTurn");
Engine g_engine = {};

bool FindEngine()
{
	return EngineFunction::Find(g_engine.canAct, GameOffsets::kFnCanAct) &&
		EngineFunction::Find(g_engine.canCancel, GameOffsets::kFnCheckCancelFree) &&
		EngineFunction::Find(g_engine.readCommands, GameOffsets::kFnReadCommands) &&
		EngineFunction::Find(g_engine.commitMove, GameOffsets::kFnCommitMove);
}

bool IsPlayer(const void* chara)
{
	return FieldAt<int>(chara, GameOffsets::kCharaObjectId) == 0;
}

void* PushedByTheWall(const void* chara)
{
	void* const attacker = FieldAt<void*>(chara, GameOffsets::kCharaLastAttacker);

	if (attacker == nullptr || IsPlayer(attacker))
		return attacker;

	return FieldAt<void*>(attacker, GameOffsets::kCharaOwner);
}

void Land(void* chara)
{
	g_engine.commitMove(chara, kWithWalls);

	if (!IsPlayer(chara))
		return;

	if (void* const pushed = PushedByTheWall(chara))
		g_engine.commitMove(pushed, kPushOnly);
}

void EndTurn(void* chara)
{
	if (!g_engine.canAct(chara))
		return;

	Land(chara);

	if (!IsPlayer(chara) || !g_engine.canAct(chara) || !g_engine.canCancel(chara))
		return;

	g_engine.readCommands(chara, kAfterMoving);
	Land(chara);
}

void __fastcall HookedFinishTurn(void* chara)
{
	EndTurn(chara);
	g_finishTurnHook.Original()(chara);
}

}

bool EngineRules::SetTurnOrder(bool active)
{
	if (active && !FindEngine())
		return false;

	return CodeVariant::Set("TurnOrder", GameOffsets::kSiteSecondCommandPass, CodeRuleBytes::kSecondCommandPass, active) &&
		g_finishTurnHook.SwitchRva(GameOffsets::kFnFinishTurn, &HookedFinishTurn, active);
}
