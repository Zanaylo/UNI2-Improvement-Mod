#include "Game/Lobby/CharaSwitchRule.h"

bool CharaSwitchRule::ShouldOffer(const Menu& menu, const PatchInfo& patch, int newestOfficial)
{
	if (!menu.room || !menu.seated || !menu.everyoneReloads || menu.items != kStockItems || !patch.active)
		return false;

	return !patch.uni2 || patch.version != newestOfficial;
}

void CharaSwitchRule::Flow::Want()
{
	m_stage = Stage::Wanted;
}

void CharaSwitchRule::Flow::Cancel()
{
	m_stage = Stage::Off;
}

bool CharaSwitchRule::Flow::IsActive() const
{
	return m_stage != Stage::Off;
}

CharaSwitchRule::Action CharaSwitchRule::Flow::Step(const Room& room)
{
	if (!IsActive() || !room.idle)
		return Action::None;

	if (m_stage == Stage::Wanted)
		return Ask(room);

	return room.asking || room.away ? Action::None : Finish();
}

CharaSwitchRule::Action CharaSwitchRule::Flow::Ask(const Room& room)
{
	if (!room.rematch || room.bothReady)
		return Finish();

	m_stage = Stage::Asked;
	return Action::OpenSelect;
}

CharaSwitchRule::Action CharaSwitchRule::Flow::Finish()
{
	m_stage = Stage::Off;
	return Action::Finish;
}
