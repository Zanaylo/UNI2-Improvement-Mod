#include "Game/Battle/BalanceRules.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Tables/CharaTables.h"
#include "Hooks/GameHook.h"
#include "Overlay/Hud/Toast.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr BalanceRules::Rule kRules[] = {
	{
		"min-damage-floor",
		"Minimum guaranteed damage at its pre-1.10 value",
		"1.10 scaled every minimum guaranteed damage to four fifths. While an older patch is "
		"loaded the mod runs the older arithmetic instead, so EX and Infinite Worth floors pay "
		"exactly what they did up to 1.05.",
		110
	}
};

constexpr int kCount = static_cast<int>(sizeof(kRules) / sizeof(kRules[0]));

typedef int(__fastcall* MinDamageFn)(void* self, void* unused, int damage);

GameHook<MinDamageFn> g_minDamageHook("MinGuaranteedDamage");

BalanceRules::Ruleset g_ruleset = BalanceRules::Ruleset::Uni2;
int g_version = 0;
bool g_active[kCount] = {};
char g_status[192] = "off";

bool g_warnedInMatch = false;
BalanceRules::Ruleset g_warnedRuleset = BalanceRules::Ruleset::Uni2;
int g_warnedChara[2] = { -1, -1 };

const uint8_t* Owner(const uint8_t* chara)
{
	if (chara == nullptr)
		return nullptr;

	uint32_t redirect = 0;

	if (TryReadDword(chara + GameOffsets::kCharaOwner, redirect) && redirect != 0)
		return reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(redirect));

	return chara;
}

int __fastcall HookedMinDamage(void* self, void* unused, int damage)
{
	if (!g_active[0] || self == nullptr)
		return g_minDamageHook.Original()(self, unused, damage);

	const uint8_t* const context = static_cast<const uint8_t*>(self);

	uint32_t base = 0;
	uint32_t charaValue = 0;

	if (!TryReadDword(context + 0x10, base) || !TryReadDword(context + 4, charaValue))
		return g_minDamageHook.Original()(self, unused, damage);

	int floor = static_cast<int>(base);

	if (floor < 1)
		return 0;

	const uint8_t* const chara =
		Owner(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(charaValue)));

	uint8_t hosei = 0;

	if (chara == nullptr || !TryReadMemory(&hosei, chara + GameOffsets::kCharaHoseiMin, 1))
		return g_minDamageHook.Original()(self, unused, damage);

	if (hosei != 0)
		floor = static_cast<int>(static_cast<unsigned>(hosei) * floor) / 100;

	return (floor * damage) / 100;
}

void Recompute()
{
	const bool legacyEra = g_ruleset == BalanceRules::Ruleset::Clr ||
		g_ruleset == BalanceRules::Ruleset::Uniel;

	for (int i = 0; i < kCount; ++i)
	{
		const bool wanted = g_minDamageHook.IsLive() &&
			(legacyEra || (g_version > 0 && g_version < kRules[i].since));

		if (wanted == g_active[i])
			continue;

		g_active[i] = wanted;

		LOG("BalanceRules: '%s' is %s", kRules[i].id, wanted ? "on" : "off");
	}
}

void Summarise()
{
	if (!g_minDamageHook.IsLive())
	{
		strncpy_s(g_status, "the damage code is not where this game version expects it", _TRUNCATE);
		return;
	}

	if (g_ruleset != BalanceRules::Ruleset::Uni2)
	{
		sprintf_s(g_status, "using %s engine rules", BalanceRules::RulesetDisplayName(g_ruleset));
		return;
	}

	if (!g_active[0])
	{
		strncpy_s(g_status, "off, using UNI2's numbers", _TRUNCATE);
		return;
	}

	sprintf_s(g_status, "using the minimum damage of version %d.%02d", g_version / 100,
		g_version % 100);
}

void WarnNonEraRoster()
{
	if (g_ruleset == BalanceRules::Ruleset::Uni2 || !GameState::IsInMatch())
	{
		g_warnedInMatch = false;
		return;
	}

	const int p1 = GameState::GetLoadedCharacter(0);
	const int p2 = GameState::GetLoadedCharacter(1);

	if (p1 < 0 && p2 < 0)
		return;

	if (g_warnedInMatch && g_warnedRuleset == g_ruleset &&
		g_warnedChara[0] == p1 && g_warnedChara[1] == p2)
	{
		return;
	}

	g_warnedInMatch = true;
	g_warnedRuleset = g_ruleset;
	g_warnedChara[0] = p1;
	g_warnedChara[1] = p2;

	const bool miss1 = p1 >= 0 && !BalanceRules::RulesetHasCharacter(g_ruleset, p1);
	const bool miss2 = p2 >= 0 && p2 != p1 && !BalanceRules::RulesetHasCharacter(g_ruleset, p2);

	if (!miss1 && !miss2)
		return;

	const char* const era = BalanceRules::RulesetDisplayName(g_ruleset);
	const char* const name1 = miss1 ? CharaTables::Name(p1) : nullptr;
	const char* const name2 = miss2 ? CharaTables::Name(p2) : nullptr;

	if (miss1 && miss2)
	{
		Toast::Show(ToastKind::Warning, era,
			"%s and %s did not exist in %s - using UNI2 fallback data",
			name1 != nullptr ? name1 : "P1", name2 != nullptr ? name2 : "P2", era);
		return;
	}

	const char* const who = miss1 ? name1 : name2;
	Toast::Show(ToastKind::Warning, era,
		"%s did not exist in %s - using UNI2 fallback data",
		who != nullptr ? who : "This character", era);
}

}

bool BalanceRules::Install()
{
	void* const target =
		reinterpret_cast<void*>(CodeSignatures::Address(GameOffsets::kFnMinGuaranteedDamage));

	if (!IsAddressInGameModule(reinterpret_cast<uintptr_t>(target)))
	{
		Summarise();
		return false;
	}

	if (!g_minDamageHook.Install(target, &HookedMinDamage))
	{
		Summarise();
		return false;
	}

	Recompute();
	Summarise();
	return true;
}

int BalanceRules::Count()
{
	return kCount;
}

const BalanceRules::Rule* BalanceRules::Get(int index)
{
	if (index < 0 || index >= kCount)
		return nullptr;

	return &kRules[index];
}

bool BalanceRules::IsActive(int index)
{
	if (index < 0 || index >= kCount)
		return false;

	return g_active[index];
}

BalanceRules::Ruleset BalanceRules::ParseRuleset(const char* text)
{
	if (text == nullptr || text[0] == '\0')
		return Ruleset::Uni2;

	if (_stricmp(text, "clr") == 0)
		return Ruleset::Clr;

	if (_stricmp(text, "uniel") == 0)
		return Ruleset::Uniel;

	return Ruleset::Uni2;
}

const char* BalanceRules::RulesetName(Ruleset ruleset)
{
	switch (ruleset)
	{
	case Ruleset::Clr:
		return "clr";
	case Ruleset::Uniel:
		return "uniel";
	default:
		return "uni2";
	}
}

const char* BalanceRules::RulesetDisplayName(Ruleset ruleset)
{
	switch (ruleset)
	{
	case Ruleset::Clr:
		return "UNI1 [cl-r]";
	case Ruleset::Uniel:
		return "UNIEL";
	default:
		return "UNI2";
	}
}

bool BalanceRules::RulesetHasCharacter(Ruleset ruleset, int charaId)
{
	if (charaId < 0)
		return false;

	switch (ruleset)
	{
	case Ruleset::Uniel:
		return charaId <= 15;
	case Ruleset::Clr:
		return charaId <= 18 || charaId == 21 || charaId == 24;
	default:
		return true;
	}
}

int BalanceRules::ExpectedRosterCount(Ruleset ruleset, int installedCount)
{
	switch (ruleset)
	{
	case Ruleset::Clr:
		return 21;
	case Ruleset::Uniel:
		return 16;
	default:
		return installedCount;
	}
}

BalanceRules::Ruleset BalanceRules::ActiveRuleset()
{
	return g_ruleset;
}

void BalanceRules::SetProfile(Ruleset ruleset, int version)
{
	g_ruleset = ruleset;
	g_version = version;
	g_warnedInMatch = false;
	Recompute();
	Summarise();
}

void BalanceRules::SetVersion(int version)
{
	SetProfile(Ruleset::Uni2, version);
}

void BalanceRules::Release()
{
	SetProfile(Ruleset::Uni2, 0);
}

void BalanceRules::OnFrame()
{
	WarnNonEraRoster();
}

const char* BalanceRules::StatusText()
{
	return g_status;
}
