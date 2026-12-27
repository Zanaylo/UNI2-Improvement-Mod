#include "Game/Menus/EnergyLabel.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/EnergyLabelRule.h"

void EnergyLabel::SetOldFrame(bool oldFrame)
{
	const uintptr_t code = CodeSignatures::Address(GameOffsets::kSiteEnergyLabels);

	if (!IsAddressInGameModule(code))
	{
		LOG("EnergyLabel: the label code was not found");
		return;
	}

	void* const left = reinterpret_cast<void*>(code + GameOffsets::kEnergyLabelLeftAt);
	void* const right = reinterpret_cast<void*>(code + GameOffsets::kEnergyLabelRightAt);
	EnergyLabelRule::Place live = {};

	if (!TryReadMemory(&live.left, left, sizeof(live.left)) || !TryReadMemory(&live.right, right, sizeof(live.right)) ||
		!EnergyLabelRule::IsKnown(live))
	{
		LOG("EnergyLabel: the label code is not the one expected, left as it is");
		return;
	}

	const EnergyLabelRule::Place wanted = EnergyLabelRule::Wanted(oldFrame);

	if (live == wanted)
		return;

	const bool written = WriteCodeBytes(left, &wanted.left, sizeof(wanted.left)) &&
		WriteCodeBytes(right, &wanted.right, sizeof(wanted.right));

	LOG("EnergyLabel: %s frame, %s", oldFrame ? "UNI1" : "UNI2", written ? "applied" : "could not be written");
}
