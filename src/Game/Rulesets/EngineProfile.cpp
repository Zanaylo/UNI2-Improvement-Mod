#include "Game/Rulesets/EngineProfile.h"

#include "Core/logger.h"
#include "Core/Text/Language.h"
#include "Game/Engine/GameState.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Overlay/Hud/Toast.h"

namespace {

struct Entry
{
	const char* name;
	bool(*set)(bool active);
};

constexpr Entry kEntries[] = {
	{ "Frame advance ends early", &EngineRules::SetFrameExit },
	{ "Command reader", &EngineRules::SetCommandReader },
	{ "A separate window for each command step", &EngineRules::SetCommandOwnWindow },
	{ "Guaranteed damage", &EngineRules::SetGuaranteedDamage },
	{ "Least damage of a hit", &EngineRules::SetLeastDamage },
	{ "Meter from the attack", &EngineRules::SetMeterGain },
	{ "Repeated moves", &EngineRules::SetRepeatedMoves },
	{ "Damage by hits and time", &EngineRules::SetDamageScale },
	{ "Hitstun by hits", &EngineRules::SetHitDecay },
	{ "Hit counter past 99", &EngineRules::SetHitCounter },
	{ "Stage width", &EngineRules::SetStageWidth },
	{ "One character at a time", &EngineRules::SetTurnOrder },
	{ "Tie against a broken GRD", &EngineRules::SetCycleTie },
	{ "Hits on the same frame", &EngineRules::SetSharedFrame },
	{ "Sides when on the same spot", &EngineRules::SetSameSpot },
	{ "Backing off mid combo loses GRD", &EngineRules::SetRetreatLoss },
	{ "GRD for advancing comes from the scripts", &EngineRules::SetScriptedPush },
	{ "Longer stop on a counter", &EngineRules::SetCounterStop },
	{ "Any touch of the wall bounces", &EngineRules::SetWallTouch },
	{ "Recovery on the wall", &EngineRules::SetWallRecover },
	{ "Air recovery by the side faced", &EngineRules::SetRecoverSide },
	{ "The first KO ends the round", &EngineRules::SetFirstKnockout },
	{ "A stop facing left drifts", &EngineRules::SetStopDrift },
	{ "Jump distance the CPU reads in 16 bits", &EngineRules::SetJumpLength },
};

static_assert(sizeof(kEntries) / sizeof(kEntries[0]) == EngineProfileTable::kRules);

Ruleset g_ruleset = Ruleset::Uni2;
uint32_t g_wanted = 0;
uint32_t g_on = 0;

const Entry& EntryOf(EngineRule rule)
{
	return kEntries[static_cast<int>(rule)];
}

bool Set(EngineRule rule, bool on)
{
	if (EngineProfileTable::Has(g_on, rule) == on)
		return true;

	if (!EntryOf(rule).set(on))
	{
		LOG("EngineProfile: '%s' could not be turned %s", EntryOf(rule).name, on ? "on" : "off");
		return false;
	}

	g_on ^= EngineProfileTable::Mask(rule);
	return true;
}

bool SetAll(uint32_t rules)
{
	bool applied = true;

	for (int i = 0; i < EngineProfileTable::kRules; ++i)
	{
		const EngineRule rule = static_cast<EngineRule>(i);
		applied = Set(rule, EngineProfileTable::Has(rules, rule)) && applied;
	}

	return applied;
}

}

bool EngineProfile::Apply(Ruleset ruleset, int version)
{
	g_ruleset = ruleset;
	g_wanted = EngineProfileTable::RulesOf(ruleset, version);

	if (SetAll(g_wanted))
	{
		LOG("EngineProfile: %s, rules %03x", Rulesets::DisplayName(ruleset), g_on);
		return true;
	}

	Release();
	Toast::Show(ToastKind::Warning, Tr("Patch not loaded"), "%s",
		Tr("The mod could not set up the older game's rules in this version of UNI2."));
	return false;
}

void EngineProfile::Release()
{
	g_ruleset = Ruleset::Uni2;
	g_wanted = 0;
	SetAll(0);
}

Ruleset EngineProfile::Active()
{
	return g_ruleset;
}

const char* EngineProfile::RuleName(EngineRule rule)
{
	return EntryOf(rule).name;
}

bool EngineProfile::IsOn(EngineRule rule)
{
	return EngineProfileTable::Has(g_on, rule);
}

bool EngineProfile::CanOverride()
{
	return GameState::AllowsTrainingTools();
}

void EngineProfile::Override(EngineRule rule, bool on)
{
	if (CanOverride())
		Set(rule, on);
}

void EngineProfile::Restore()
{
	SetAll(g_wanted);
}

void EngineProfile::OnFrame()
{
	if (g_on != g_wanted && !CanOverride())
		Restore();
}
