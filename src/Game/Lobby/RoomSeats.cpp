#include "Game/Lobby/RoomSeats.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

namespace {

template <typename T>
T Read(uintptr_t rva)
{
	return *reinterpret_cast<const T*>(RvaToAddress(rva));
}

}

uint16_t RoomSeats::MemberAt(int seat)
{
	return Read<uint16_t>(GameOffsets::kRoomOrder + seat * sizeof(uint16_t));
}

uint16_t RoomSeats::LocalMember()
{
	return Read<uint16_t>(GameOffsets::kRoomLocalMember);
}

uint16_t RoomSeats::Owner()
{
	return Read<uint16_t>(GameOffsets::kRoomOwner);
}

uint64_t RoomSeats::SteamIdOf(uint16_t member)
{
	if (member >= GameOffsets::kRoomMembers)
		return 0;

	return Read<uint64_t>(GameOffsets::kRoomMemberSteamIds + member * GameOffsets::kRoomMemberNetStride);
}
