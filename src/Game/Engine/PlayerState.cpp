#include "Game/Engine/PlayerState.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/HitboxData.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Rulesets/EngineProfile.h"

#include <cstring>

namespace {

thread_local uint8_t t_snapshot[GameOffsets::kPlayerDataSize] = {};
thread_local const void* t_snapshotOwner = nullptr;

struct Snapshot
{
	explicit Snapshot(void* playerData)
	{
		t_snapshotOwner = TryReadMemory(t_snapshot, playerData, GameOffsets::kPlayerDataSize)
			? playerData : nullptr;
	}

	~Snapshot()
	{
		t_snapshotOwner = nullptr;
	}

	Snapshot(const Snapshot&) = delete;
	Snapshot& operator=(const Snapshot&) = delete;
};

template <typename T>
bool ReadAt(void* object, uintptr_t offset, T& out)
{
	if (object == t_snapshotOwner && offset + sizeof(T) <= GameOffsets::kPlayerDataSize)
	{
		memcpy(&out, t_snapshot + offset, sizeof(T));
		return true;
	}

	return TryReadMemory(&out, reinterpret_cast<const uint8_t*>(object) + offset, sizeof(T));
}

uint32_t ReadTimedRecord(void* playerData, uintptr_t valueOffset, uintptr_t timeOffset)
{
	int32_t time = 0;
	if (!ReadAt(playerData, timeOffset, time) || time <= 0)
		return 0;

	uint32_t value = 0;
	if (!ReadAt(playerData, valueOffset, value))
		return 0;

	return value;
}

struct ContextSnapshot
{
	bool hasContext;
	uint32_t statusWord;
	uint32_t statusA;
	uint32_t statusB;
	uint32_t statusC;
	uint32_t mvStatus;
	bool hasRecord;
	uint8_t cancelFlagsA;
	uint8_t cancelFlagsB;
	uint8_t cancelFree;
	uint8_t stance;
	uint8_t invulnKind;
};

void ReadContextAndRecord(uint32_t context, ContextSnapshot& out)
{
	memset(&out, 0, sizeof(out));
	out.cancelFree = 1;
	out.stance = GameOffsets::kStatusStand;

	if (context < 0x10000 || (context & 3) != 0)
		return;

	__try
	{
		const uint8_t* const ctx = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(context));

		memcpy(&out.statusWord, ctx + GameOffsets::kContextStatusWord, sizeof(out.statusWord));
		memcpy(&out.statusA, ctx + GameOffsets::kContextStatusA, sizeof(out.statusA));
		memcpy(&out.statusB, ctx + GameOffsets::kContextStatusB, sizeof(out.statusB));
		memcpy(&out.statusC, ctx + GameOffsets::kContextStatusC, sizeof(out.statusC));
		memcpy(&out.mvStatus, ctx + GameOffsets::kContextMvStatus, sizeof(out.mvStatus));
		out.hasContext = true;

		const uint32_t record = *reinterpret_cast<const uint32_t*>(ctx + GameOffsets::kFrameObjectRecord);
		if (record >= 0x10000 && (record & 3) == 0)
		{
			const uint8_t* const rec = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(record));
			out.cancelFlagsA = *(rec + GameOffsets::kCancelFlagsA);
			out.cancelFlagsB = *(rec + GameOffsets::kCancelFlagsB);
			out.cancelFree = *(rec + GameOffsets::kFrameObjectCancelFree);
			out.stance = *(rec + GameOffsets::kFrameRecordStance);
			out.invulnKind = *(rec + GameOffsets::kFrameRecordInvulnKind);
			out.hasRecord = true;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}

void ApplyCancelFlags(void* playerData, const ContextSnapshot& ctx, PlayerState::State& out)
{
	out.hasCancelFlags = false;
	out.cancelFlagsA = 0;
	out.cancelFlagsB = 0;

	if (!ctx.hasRecord)
		return;

	out.hasCancelFlags = true;
	out.cancelFlagsA = ctx.cancelFlagsA;
	out.cancelFlagsB = ctx.cancelFlagsB;
	out.cancelNormal = ctx.cancelFlagsA;
	out.cancelSpecial = ctx.cancelFlagsB;

	int32_t boostTime = 0;
	if (!ReadAt(playerData, GameOffsets::kPlayerDataCancelBoostTime, boostTime) || boostTime <= 0)
		return;

	uint16_t boost = 0;
	if (!ReadAt(playerData, GameOffsets::kPlayerDataCancelBoost, boost))
		return;

	const uint8_t normal = static_cast<uint8_t>(boost & 0xff);
	const uint8_t special = static_cast<uint8_t>(boost >> 8);

	if (normal != GameOffsets::kCancelBoostNone)
		out.cancelNormal = normal;
	if (special != GameOffsets::kCancelBoostNone)
		out.cancelSpecial = special;
}

void ApplyCancelFree(void* playerData, const ContextSnapshot& ctx, PlayerState::State& out)
{
	out.cancelFree = true;

	for (int i = 0; i < GameOffsets::kPlayerDataCancelOverrideCount; ++i)
	{
		const uintptr_t overrideRecord = GameOffsets::kPlayerDataCancelOverride +
			static_cast<uintptr_t>(i) * GameOffsets::kPlayerDataCancelOverrideStride;

		int32_t time = 0;
		if (!ReadAt(playerData, overrideRecord + 0xc, time) || time <= 0)
			continue;

		uint8_t value = 0;
		out.cancelFree = ReadAt(playerData, overrideRecord, value) ? value != 0 : true;
		return;
	}

	if (ctx.hasRecord)
		out.cancelFree = ctx.cancelFree != 0;
}

void ReadBoxPicture(void* playerData, PlayerState::State& out)
{
	out.attackBoxes = -1;
	out.normalBoxMask = 0;
	out.counterWindow = false;
	for (int i = 0; i < 4; ++i)
		out.boxCounts[i] = 0;

	HitboxData::FrameObject frame = {};
	HitboxData::Box boxes[HitboxData::kMaxBoxes] = {};
	int count = 0;
	if (!HitboxData::ResolveAndReadBoxes(playerData, frame, boxes, HitboxData::kMaxBoxes, count))
		return;

	for (int i = 0; i < HitboxData::kArrayCount && i < 4; ++i)
		out.boxCounts[i] = frame.counts[i];

	out.attackBoxes = 0;

	for (int i = 0; i < count; ++i)
	{
		if (boxes[i].arrayIndex == HitboxData::BoxArray_Attack)
		{
			++out.attackBoxes;
			continue;
		}

		if (boxes[i].arrayIndex != HitboxData::BoxArray_Normal)
			continue;

		if (boxes[i].index >= 0 && boxes[i].index < 32)
			out.normalBoxMask |= 1u << boxes[i].index;
	}
}

bool HasActiveProjectile(void* playerData, uint32_t ownedObjects)
{
	if (ownedObjects == 0)
		return false;

	void* effects[MemoryMap::kEffectCacheMax] = {};
	const int count = MemoryMap::EnumerateEffectSlotsCached(effects, MemoryMap::kEffectCacheMax);

	for (int i = 0; i < count; ++i)
	{
		uint32_t owner = 0;
		if (!MemoryMap::ReadStructDword(effects[i], GameOffsets::kCharaOwner, owner))
			continue;

		if (reinterpret_cast<void*>(owner) != playerData)
			continue;

		HitboxData::FrameObject frame = {};
		HitboxData::Box boxes[HitboxData::kMaxBoxes] = {};
		int count = 0;
		if (!HitboxData::ResolveAndReadBoxes(effects[i], frame, boxes, HitboxData::kMaxBoxes, count))
			continue;

		for (int b = 0; b < count; ++b)
		{
			if (boxes[b].arrayIndex == HitboxData::BoxArray_Attack)
				return true;
		}
	}

	return false;
}

}

bool PlayerState::ReadReadiness(void* playerData, Readiness& out)
{
	uint32_t context = 0;
	uint32_t reaction = 0;

	if (playerData == nullptr || !ReadAt(playerData, GameOffsets::kCharaFrameObject, context) ||
		!ReadAt(playerData, GameOffsets::kPlayerDataInReaction, reaction))
	{
		return false;
	}

	ContextSnapshot snapshot = {};
	ReadContextAndRecord(context, snapshot);

	State state = {};
	state.stance = snapshot.stance;
	state.inReaction = reaction != 0;
	ApplyCancelFree(playerData, snapshot, state);
	ReadAt(playerData, GameOffsets::kPlayerDataStunTimer, state.stunTimer);
	ReadAt(playerData, GameOffsets::kPlayerDataPosStateValue, state.stanceOverride);
	ReadAt(playerData, GameOffsets::kPlayerDataPosStateTime, state.stanceOverrideTime);

	out.canAct = CanActByFrame(state);
	out.airborne = IsAirborne(state);
	return true;
}

bool PlayerState::Read(void* playerData, State& out)
{
	if (playerData == nullptr)
		return false;

	out = State();

	const Snapshot snapshot(playerData);

	uint32_t frameUpdate = 0;
	const bool core =
		ReadAt(playerData, GameOffsets::kPlayerDataPattern, out.pattern) &&
		ReadAt(playerData, GameOffsets::kPlayerDataFrameIndex, out.frameIndex) &&
		ReadAt(playerData, GameOffsets::kPlayerDataFrameFlag, out.frameFlag) &&
		ReadAt(playerData, GameOffsets::kPlayerDataFrameUpdate, frameUpdate) &&
		ReadAt(playerData, GameOffsets::kPlayerDataMvCountFrame, out.mvCountFrame) &&
		ReadAt(playerData, GameOffsets::kPlayerDataMvFlagA, out.mvFlagA) &&
		ReadAt(playerData, GameOffsets::kPlayerDataMvFlagB, out.mvFlagB) &&
		ReadAt(playerData, GameOffsets::kPlayerDataMvValue, out.mvValue);

	if (!core)
		return false;

	out.frameUpdate = frameUpdate == 1;

	uint32_t actionable = 0;
	ReadAt(playerData, GameOffsets::kPlayerDataActionable, actionable);
	out.actionable = actionable != 0;
	out.actionableRaw = actionable;

	if (!ReadAt(playerData, GameOffsets::kPlayerDataActionLock, out.actionLock))
		out.actionLock = 0;

	for (int i = 0; i < GameOffsets::kMoveCodeExCount; ++i)
	{
		if (!ReadAt(playerData,
			GameOffsets::kPlayerDataMoveCodeEx + static_cast<uintptr_t>(i) * 4, out.moveCodeEx[i]))
		{
			out.moveCodeEx[i] = 0;
		}
	}

	out.actionKind = out.moveCodeEx[0];

	uint32_t context = 0;
	ReadAt(playerData, GameOffsets::kCharaFrameObject, context);

	ContextSnapshot ctxSnapshot = {};
	ReadContextAndRecord(context, ctxSnapshot);

	ApplyCancelFlags(playerData, ctxSnapshot, out);
	ApplyCancelFree(playerData, ctxSnapshot, out);

	if (!ReadAt(playerData, GameOffsets::kPlayerDataCommand, out.command))
		out.command = 0;

	ReadAt(playerData, GameOffsets::kPlayerDataRunning, out.running);
	ReadAt(playerData, GameOffsets::kPlayerDataAirJumpOK, out.airJumpOK);

	ReadAt(playerData, GameOffsets::kPlayerDataPosStateValue, out.stanceOverride);
	if (!ReadAt(playerData, GameOffsets::kPlayerDataPosStateTime, out.stanceOverrideTime))
		out.stanceOverrideTime = 0;

	int32_t baseY = 0;
	int32_t offsetY = 0;
	if (ReadAt(playerData, GameOffsets::kPlayerDataBaseY, baseY) &&
		ReadAt(playerData, GameOffsets::kPlayerDataOffsetY, offsetY))
	{
		out.positionY = baseY + offsetY;
	}

	ReadAt(playerData, GameOffsets::kPlayerDataHitstop, out.hitstop);
	ReadAt(playerData, GameOffsets::kPlayerDataStunTimer, out.stunTimer);

	uint8_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
	ReadAt(playerData, GameOffsets::kPlayerDataMutekiA0, a0);
	ReadAt(playerData, GameOffsets::kPlayerDataMutekiB0, b0);
	ReadAt(playerData, GameOffsets::kPlayerDataMutekiA1, a1);
	ReadAt(playerData, GameOffsets::kPlayerDataMutekiB1, b1);
	out.mutekiStrike = a0 > a1 ? a0 : a1;
	out.mutekiThrow = b0 > b1 ? b0 : b1;

	out.attrInvuln = ReadTimedRecord(playerData, GameOffsets::kPlayerDataHitCheckInvuln,
		GameOffsets::kPlayerDataHitCheckInvulnTime);
	out.attackAttrs = ReadTimedRecord(playerData, GameOffsets::kPlayerDataHitCheckAttack,
		GameOffsets::kPlayerDataHitCheckAttackTime);

	int32_t atemiTime = 0;
	ReadAt(playerData, GameOffsets::kPlayerDataAtemiTime, atemiTime);
	out.atemiWindow = atemiTime > 0;
	if (!out.atemiWindow || !ReadAt(playerData, GameOffsets::kPlayerDataAtemiBox, out.atemiBox))
		out.atemiBox = -1;

	uint32_t existFlags = 0;
	ReadAt(playerData, GameOffsets::kCharaExistFlags, existFlags);
	out.existNoKurai = (existFlags & GameOffsets::kExistNoKuraiHantei) != 0;

	if (!ReadAt(playerData, GameOffsets::kPlayerDataHurtboxCount, out.hurtboxCount))
		out.hurtboxCount = 1;

	int32_t armorCount = 0;
	uint8_t armorFlag = 0;
	ReadAt(playerData, GameOffsets::kPlayerDataArmorCount, armorCount);
	ReadAt(playerData, GameOffsets::kPlayerDataArmorFlag, armorFlag);
	out.armor = armorCount > 0 && armorFlag != 0;

	ReadAt(playerData, GameOffsets::kPlayerDataShield, out.shield);
	ReadAt(playerData, GameOffsets::kPlayerDataVGuardTime, out.vguardTime);

	if (ctxSnapshot.hasContext)
	{
		out.hasContext = true;
		out.statusWord = ctxSnapshot.statusWord;
		out.statusA = ctxSnapshot.statusA;
		out.statusB = ctxSnapshot.statusB;
		out.statusC = ctxSnapshot.statusC;
		out.mvStatus = ctxSnapshot.mvStatus;
	}

	uint32_t reaction = 0;
	out.inReaction = ReadAt(playerData, GameOffsets::kPlayerDataInReaction, reaction) &&
		reaction != 0;

	// The arcade's neutral never calls SetMoveableFlag, so the flag reads 0 on a character standing free.
	if (EngineProfile::Active() == Ruleset::Arcade)
		out.actionable = CanActByFrame(out);

	if (!ReadAt(playerData, GameOffsets::kPlayerDataTechWindow, out.techWindow))
		out.techWindow = 0;

	if (!ReadAt(playerData, GameOffsets::kPlayerDataUkemiTime, out.ukemiTime))
		out.ukemiTime = 0;

	ReadBoxPicture(playerData, out);

	out.counterWindow = out.atemiWindow &&
		out.atemiBox >= 0 && out.atemiBox < GameOffsets::kEtcBoxCount &&
		(out.normalBoxMask & (1u << (GameOffsets::kEtcBoxFirst + out.atemiBox))) != 0;

	out.stance = ctxSnapshot.stance;
	out.invulnKind = ctxSnapshot.invulnKind;

	if (!ReadAt(playerData, GameOffsets::kCharaCounterState, out.counterState))
		out.counterState = 0;

	if (!ReadAt(playerData, GameOffsets::kPlayerDataShieldSuccess, out.shieldSuccess))
		out.shieldSuccess = 0;

	if (!ReadAt(playerData, GameOffsets::kCharaObjectCount, out.ownedObjects))
		out.ownedObjects = 0;

	out.projectileActive = HasActiveProjectile(playerData, out.ownedObjects);
	return true;
}

uint16_t PlayerState::GetInvuln(const State& state)
{
	const bool discounted = (state.moveCodeEx[3] & GameOffsets::kMoveCode3Anten) != 0 ||
		(state.moveCodeEx[6] & GameOffsets::kMoveCode6SousaiMuteki) != 0;

	uint16_t invuln = 0;

	switch (state.invulnKind)
	{
	case kInvulnHighMid: invuln |= Invuln_HighMid; break;
	case kInvulnLowMid:  invuln |= Invuln_LowMid; break;
	case kInvulnStrike:  invuln |= Invuln_Strike; break;
	case kInvulnThrow:   invuln |= Invuln_Throw; break;
	case kInvulnBoth:    invuln |= Invuln_Full; break;
	default: break;
	}

	if (state.attrInvuln & GameOffsets::kHitCheckHead)     invuln |= Invuln_Head;
	if (state.attrInvuln & GameOffsets::kHitCheckBody)     invuln |= Invuln_Body;
	if (state.attrInvuln & GameOffsets::kHitCheckLegs)     invuln |= Invuln_Legs;
	if (state.attrInvuln & GameOffsets::kHitCheckFireBall) invuln |= Invuln_Projectile;
	if (state.attrInvuln & GameOffsets::kHitCheckThrow)    invuln |= Invuln_Throw;
	if (state.attrInvuln & GameOffsets::kHitCheckAirDive)  invuln |= Invuln_Dive;

	if (!discounted)
	{
		if (state.mutekiStrike > 0)
			invuln |= Invuln_Strike;
		if (state.mutekiThrow > 0)
			invuln |= Invuln_Throw;

		if (state.existNoKurai || state.hurtboxCount == 0)
			invuln |= Invuln_Strike;
	}

	if ((invuln & Invuln_Strike) != 0 && (invuln & Invuln_Throw) != 0)
		invuln |= Invuln_Full;

	if ((invuln & Invuln_Full) != 0)
		return Invuln_Full;

	return invuln;
}

int PlayerState::ReadCatchBoxIndex(void* playerData)
{
	if (playerData == nullptr)
		return -1;

	int32_t time = 0;
	if (!ReadAt(playerData, GameOffsets::kPlayerDataAtemiTime, time) || time <= 0)
		return -1;

	int16_t box = 0;
	if (!ReadAt(playerData, GameOffsets::kPlayerDataAtemiBox, box))
		return -1;

	if (box < 0 || box >= GameOffsets::kEtcBoxCount)
		return -1;

	return GameOffsets::kEtcBoxFirst + box;
}

int PlayerState::ReadFrameDisplayRaw(uint32_t* out, int count)
{
	if (out == nullptr || count <= 0)
		return 0;

	uint32_t object = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFrameDisplayPointer)),
		object) || object == 0)
	{
		return 0;
	}

	int read = 0;
	for (int i = 0; i < count; ++i)
	{
		if (!TryReadDword(reinterpret_cast<const void*>(object + 0x10 + i * 4), out[i]))
			break;

		++read;
	}

	return read;
}

bool PlayerState::ReadFrameDisplay(FrameDisplay& out)
{
	uint32_t object = 0;
	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFrameDisplayPointer)),
		object) || object == 0)
	{
		return false;
	}

	void* base = reinterpret_cast<void*>(static_cast<uintptr_t>(object));

	int32_t startup = 0;
	int32_t total = 0;
	int32_t advantage = 0;

	if (!ReadAt(base, GameOffsets::kFrameDisplayStartup, startup) ||
		!ReadAt(base, GameOffsets::kFrameDisplayTotal, total) ||
		!ReadAt(base, GameOffsets::kFrameDisplayAdvantage, advantage))
	{
		return false;
	}

	if (startup < 0 || startup > 9999 || total < 0 || total > 99999 ||
		advantage < -9999 || advantage > 9999)
	{
		return false;
	}

	out.startup = startup;
	out.total = total;
	out.advantage = advantage;
	return true;
}
