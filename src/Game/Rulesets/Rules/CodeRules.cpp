#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/CodeRuleBytes.h"
#include "Game/Rulesets/Rules/CodeVariant.h"
#include "Game/Rulesets/Rules/EngineRules.h"

bool EngineRules::SetFrameExit(bool active)
{
	return CodeVariant::Set("FrameExit", GameOffsets::kSiteFrameAdvanceExit, CodeRuleBytes::kFrameExit, active);
}

bool EngineRules::SetLeastDamage(bool active)
{
	return CodeVariant::Set("LeastDamage", GameOffsets::kSiteLeastDamage, CodeRuleBytes::kLeastDamage, active);
}

bool EngineRules::SetCycleTie(bool active)
{
	const bool first = CodeVariant::Set("CycleTie", GameOffsets::kSiteCycleTieFirst, CodeRuleBytes::kCycleTieFirst, active);
	const bool second = CodeVariant::Set("CycleTie", GameOffsets::kSiteCycleTieSecond, CodeRuleBytes::kCycleTieSecond, active);

	return first && second;
}

bool EngineRules::SetSharedFrame(bool active)
{
	const bool guard = CodeVariant::Set("SharedFrame", GameOffsets::kSiteSharedGuard, CodeRuleBytes::kSharedGuard, active);
	const bool damage = CodeVariant::Set("SharedFrame", GameOffsets::kSiteSharedDamage, CodeRuleBytes::kSharedDamage, active);

	return guard && damage;
}

bool EngineRules::SetSameSpot(bool active)
{
	const bool push = CodeVariant::Set("SameSpot", GameOffsets::kSiteSameSpotPush, CodeRuleBytes::kSameSpotPush, active);
	const bool facing = CodeVariant::Set("SameSpot", GameOffsets::kSiteSameSpotFacing, CodeRuleBytes::kSameSpotFacing, active);

	return push && facing;
}

bool EngineRules::SetRetreatLoss(bool active)
{
	return CodeVariant::Set("RetreatLoss", GameOffsets::kSiteRetreatLoss, CodeRuleBytes::kRetreatLoss, active);
}

bool EngineRules::SetScriptedPush(bool active)
{
	return CodeVariant::Set("ScriptedPush", GameOffsets::kSitePushGrd, CodeRuleBytes::kScriptedPush, active);
}

bool EngineRules::SetCounterStop(bool active)
{
	return CodeVariant::Set("CounterStop", GameOffsets::kSiteCounterStop, CodeRuleBytes::kCounterStop, active);
}

bool EngineRules::SetWallTouch(bool active)
{
	return CodeVariant::Set("WallTouch", GameOffsets::kSiteWallTouch, CodeRuleBytes::kWallTouch, active);
}

bool EngineRules::SetRecoverSide(bool active)
{
	const bool forward = CodeVariant::Set("RecoverSide", GameOffsets::kSiteRecoverForward, CodeRuleBytes::kRecoverForward, active);
	const bool back = CodeVariant::Set("RecoverSide", GameOffsets::kSiteRecoverBack, CodeRuleBytes::kRecoverBack, active);

	return forward && back;
}

bool EngineRules::SetStopDrift(bool active)
{
	return CodeVariant::Set("StopDrift", GameOffsets::kSiteSpeedCapStop, CodeRuleBytes::kStopDrift, active);
}

bool EngineRules::SetJumpLength(bool active)
{
	return CodeVariant::Set("JumpLength", GameOffsets::kSiteJumpLength, CodeRuleBytes::kJumpLength, active);
}

bool EngineRules::SetHitCounter(bool active)
{
	return CodeVariant::Set("HitCounter", GameOffsets::kSiteHitCounterLimit, CodeRuleBytes::kHitCounter, active);
}

bool EngineRules::SetStageWidth(bool active)
{
	bool applied = CodeVariant::Set("StageWidth", GameOffsets::kSiteStageWidthAtLoad,
		CodeRuleBytes::kStageWidthAtLoad, active);

	for (const uintptr_t site : GameOffsets::kSiteStageWidth)
		applied = CodeVariant::Set("StageWidth", site, CodeRuleBytes::kStageWidth, active) && applied;

	return applied;
}
