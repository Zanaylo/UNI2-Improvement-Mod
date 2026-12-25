#include "Game/Lobby/RoomCharacterRule.h"

#include "Game/Characters/CharaSlots.h"

#include <algorithm>
#include <iterator>

namespace {

constexpr int kPreferredStandIn = 0;
constexpr int kFirstColour = 0;
constexpr int kNoPart = -1;

bool Has(const std::vector<int>& roster, int character)
{
	return std::find(roster.begin(), roster.end(), character) != roster.end();
}

bool IsOutside(int character, const std::vector<int>& roster)
{
	if (roster.empty() || character < 0 || character == CharaSlots::kRandom)
		return false;

	return !Has(roster, character);
}

}

bool RoomCharacterRule::Hides(int character, const std::vector<int>& shipped, bool sharedByRoom)
{
	return !sharedByRoom && IsOutside(character, shipped);
}

RoomCharacterRule::Reason RoomCharacterRule::Judge(int character, const std::vector<int>& shipped,
	const Standing& standing)
{
	if (standing.decidedHere && !standing.inPatch)
		return Reason::NotInPatch;

	return Hides(character, shipped, standing.sharedByRoom) ? Reason::NotShared : Reason::None;
}

void RoomCharacterRule::StandIn(Pick& pick, const std::vector<int>& roster)
{
	pick.character = roster.empty() || Has(roster, kPreferredStandIn) ? kPreferredStandIn : roster.front();
	pick.colour = kFirstColour;
	std::fill(std::begin(pick.colourParts), std::end(pick.colourParts), kNoPart);
}

bool RoomCharacterRule::Replace(Pick& pick, const std::vector<int>& roster)
{
	if (!IsOutside(pick.character, roster))
		return false;

	StandIn(pick, roster);
	return true;
}
