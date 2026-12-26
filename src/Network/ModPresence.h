#pragma once

#include "Network/ModHandshake.h"
#include "Network/NetLink.h"

#include <cstdint>

namespace ModPresence
{
	constexpr int kMaxMembers = 16;
	constexpr int kVersionBytes = 32;

	struct Member
	{
		uint64_t id;
		char version[kVersionBytes];
		char pick[ModHandshake::kDataIdBytes];
		bool hasMod;
		bool hasGekko;
		bool reloadsRematch;
	};

	void SetPick(const char* pick);
	void AnnounceRematchReload();
	bool AnnounceChoosing(bool choosing);
	void Tick(const NetLink::Snapshot& snapshot);

	bool InRoom();
	int RoomSize();
	int ModCount();
	int GekkoCount();
	bool MemberAt(int index, Member& out);

	bool HasMember(uint64_t id);
	bool PeerHasMod(uint64_t id);
	bool PeerHasGekko(uint64_t id);
	bool ReloadsRematch(uint64_t id);
	bool IsChoosing(uint64_t id);
	bool FindMember(uint64_t id, Member& out);
	bool IsSelf(uint64_t id);
}
