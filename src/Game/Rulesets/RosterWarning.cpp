#include "Game/Rulesets/RosterWarning.h"

#include "Core/Text/Language.h"
#include "Game/Engine/GameState.h"
#include "Game/Rulesets/EngineProfile.h"
#include "Game/Tables/CharaTables.h"
#include "Overlay/Hud/Toast.h"

namespace {

struct Pair
{
	Ruleset ruleset;
	int first;
	int second;

	bool operator==(const Pair& other) const
	{
		return ruleset == other.ruleset && first == other.first && second == other.second;
	}
};

constexpr Pair kNobody = { Ruleset::Uni2, -1, -1 };

Pair g_warned = kNobody;

const char* NameOf(int character, const char* fallback)
{
	const char* const name = CharaTables::Name(character);
	return name != nullptr ? name : fallback;
}

}

void RosterWarning::OnFrame()
{
	const Ruleset ruleset = EngineProfile::Active();

	if (ruleset == Ruleset::Uni2 || !GameState::IsInMatch())
	{
		g_warned = kNobody;
		return;
	}

	const Pair loaded = { ruleset, GameState::GetLoadedCharacter(0), GameState::GetLoadedCharacter(1) };

	if ((loaded.first < 0 && loaded.second < 0) || g_warned == loaded)
		return;

	g_warned = loaded;

	const bool firstMissing = loaded.first >= 0 && !Rulesets::HasCharacter(ruleset, loaded.first);
	const bool secondMissing = loaded.second >= 0 && loaded.second != loaded.first &&
		!Rulesets::HasCharacter(ruleset, loaded.second);

	if (!firstMissing && !secondMissing)
		return;

	const char* const era = Rulesets::DisplayName(ruleset);

	if (firstMissing && secondMissing)
	{
		Toast::Show(ToastKind::Warning, era, Tr("%s and %s did not exist in %s - using UNI2 fallback data"),
			NameOf(loaded.first, "P1"), NameOf(loaded.second, "P2"), era);
		return;
	}

	Toast::Show(ToastKind::Warning, era, Tr("%s did not exist in %s - using UNI2 fallback data"),
		NameOf(firstMissing ? loaded.first : loaded.second, "This character"), era);
}
