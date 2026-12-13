#include "Training/Meter/ChargeReader.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/PlayerState.h"

#include <cstdint>
#include <cstring>

namespace {

bool ReadKeyRing(void* chara, ChargeMeter::KeyRing& out)
{
	const uint8_t* const base = static_cast<const uint8_t*>(chara);

	int32_t head = 0;
	uint32_t vecBegin = 0;
	uint32_t vecEnd = 0;

	if (!TryReadMemory(&head, base + GameOffsets::kPlayerDataKeyBufferHead, sizeof(head)) ||
		!TryReadMemory(&vecBegin, base + GameOffsets::kPlayerDataVectorBegin, sizeof(vecBegin)) ||
		!TryReadMemory(&vecEnd, base + GameOffsets::kPlayerDataVectorEnd, sizeof(vecEnd)))
	{
		return false;
	}

	if (head < 0 || head >= ChargeMeter::kRingCapacity)
		return false;

	constexpr size_t kRawBytes = ChargeMeter::kRingCapacity * GameOffsets::kPlayerDataVectorStride;
	if (vecBegin < 0x10000 || (vecBegin & 3) != 0 || vecEnd < vecBegin + kRawBytes)
		return false;

	uint8_t raw[kRawBytes] = {};
	if (!TryReadMemory(raw, reinterpret_cast<const void*>(static_cast<uintptr_t>(vecBegin)), kRawBytes))
		return false;

	out.head = head;
	for (int i = 0; i < ChargeMeter::kRingCapacity; ++i)
	{
		const uint8_t* const entry = raw + i * GameOffsets::kPlayerDataVectorStride;
		memcpy(&out.entries[i].frames, entry + 0x00, sizeof(int32_t));
		memcpy(&out.entries[i].held, entry + 0x04, sizeof(uint32_t));
		memcpy(out.entries[i].buttonHold, entry + 0x10, sizeof(out.entries[i].buttonHold));
	}

	return true;
}

bool ReadFacingLeft(void* chara, bool airborne)
{
	const uint8_t* const base = static_cast<const uint8_t*>(chara);

	uint8_t facing = 0;
	uint8_t facingAlt = 0;
	if (!TryReadMemory(&facing, base + GameOffsets::kPlayerDataFacing, sizeof(facing)))
		return false;

	if (!airborne &&
		TryReadMemory(&facingAlt, base + GameOffsets::kPlayerDataFacingAlt, sizeof(facingAlt)) &&
		facing != facingAlt)
	{
		return facing == 0;
	}

	return facing != 0;
}

}

bool ChargeReader::ReadPlayer(int player, PlayerState& out)
{
	out = {};

	const int charaId = GameState::GetLoadedCharacter(player);
	const ChargeMeter::MoveSpec* specs = nullptr;
	int specCount = 0;

	if (!ChargeMeter::GetCharacterSpecs(charaId, specs, specCount) || specCount <= 0)
		return false;

	void* const chara = MemoryMap::GetCharaSlot(player);
	if (chara == nullptr || !MemoryMap::IsSlotActive(chara))
		return false;

	ChargeMeter::KeyRing ring = {};
	if (!ReadKeyRing(chara, ring))
		return false;

	::PlayerState::State state = {};
	const bool airborne = ::PlayerState::Read(chara, state) && ::PlayerState::IsAirborne(state);
	const bool facingLeft = ReadFacingLeft(chara, airborne);

	out.charaId = charaId;
	out.facingLeft = facingLeft;
	out.airborne = airborne;
	out.slotCount = specCount > ChargeMeter::kMaxSlots ? ChargeMeter::kMaxSlots : specCount;

	for (int i = 0; i < out.slotCount; ++i)
		out.slots[i] = ChargeMeter::EvaluateSlot(ring, specs[i], facingLeft, airborne);

	return true;
}
