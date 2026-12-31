#include "Training/Meter/LateDefenceNotice.h"

#include "Core/Config/Settings.h"
#include "Core/Config/interfaces.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/OnlineState.h"
#include "Game/Engine/PlayerState.h"
#include "Game/Replays/ReplayState.h"
#include "Training/Meter/LateDefence.h"

#include <Windows.h>

#include <cstdio>

namespace {

using SetNotice_t = void(__thiscall*)(void* notices, const char* text, int style);

constexpr int kThrowCodeIndex = 7;
constexpr uint32_t kAnyGuard = LateDefence::kGuardStand | LateDefence::kGuardAir | LateDefence::kGuardCrouch;

LateDefence::History g_history;
int g_frame = 0;
int g_lastGameFrame = -1;

template <typename T>
T At(const uint8_t* base, uintptr_t offset)
{
	return *reinterpret_cast<const T*>(base + offset);
}

int ReadInt(uintptr_t rva)
{
	return *reinterpret_cast<const int*>(RvaToAddress(rva));
}

bool FrameAdvanced()
{
	const int gameFrame = ReadInt(GameOffsets::kFrameCounterA);

	if (gameFrame == g_lastGameFrame)
		return false;

	g_lastGameFrame = gameFrame;
	++g_frame;
	return true;
}

uint8_t MirrorLever(uint8_t lever)
{
	constexpr uint8_t kMirrored[] = { 0, 3, 2, 1, 6, 5, 4, 9, 8, 7 };
	return lever < sizeof(kMirrored) ? kMirrored[lever] : 0;
}

uint8_t ReadIncomingGuard(const uint8_t* chara)
{
	if (At<int32_t>(chara, GameOffsets::kPlayerDataPendingHits) <= 0)
		return 0;

	const uint8_t* const source = At<const uint8_t*>(chara, GameOffsets::kPlayerDataPendingHitSource);
	const uint32_t* const attack = At<const uint32_t*>(chara, GameOffsets::kPlayerDataPendingHitAttack);

	if (source == nullptr || attack == nullptr)
		return 0;

	uint32_t guard = *attack;

	if (At<int32_t>(source, GameOffsets::kCharaGuardFlagTime) > 0)
		guard |= At<uint32_t>(source, GameOffsets::kCharaGuardFlag);

	return static_cast<uint8_t>(guard & kAnyGuard);
}

void ReadFighter(const uint8_t* chara, const PlayerState::Readiness& readiness, LateDefence::Fighter& out)
{
	const uint32_t input = At<uint32_t>(chara, GameOffsets::kPlayerDataCurrentInput);
	const uint8_t lever = static_cast<uint8_t>(input >> GameOffsets::kInputLeverShift);
	const bool facesLeft = At<uint8_t>(chara, GameOffsets::kPlayerDataFacing) != 0;
	const uint32_t throwCode = At<uint32_t>(chara,
		GameOffsets::kPlayerDataMoveCodeEx + kThrowCodeIndex * sizeof(uint32_t));

	out.pattern = At<uint16_t>(chara, GameOffsets::kPlayerDataPattern);
	out.x = At<int32_t>(chara, GameOffsets::kPlayerDataBaseX) + At<int32_t>(chara, GameOffsets::kPlayerDataOffsetX);
	out.lever = facesLeft ? MirrorLever(lever) : lever;
	out.buttons = static_cast<uint8_t>(input & GameOffsets::kInputButtonMask);
	out.incomingGuard = ReadIncomingGuard(chara);
	out.reacting = At<uint32_t>(chara, GameOffsets::kPlayerDataInReaction) != 0;
	out.canBlock = readiness.canAct || (out.pattern >= GameOffsets::kPatternGuardStand &&
		out.pattern <= GameOffsets::kPatternGuardAir);
	out.airborne = readiness.airborne;
	out.untechableThrow = (throwCode & GameOffsets::kMoveCode7Untechable) != 0;
}

bool ReadFrame(void* const (&charas)[LateDefence::kFighters], LateDefence::Frame& out)
{
	PlayerState::Readiness readiness[LateDefence::kFighters] = {};

	for (int side = 0; side < LateDefence::kFighters; ++side)
	{
		if (!PlayerState::ReadReadiness(charas[side], readiness[side]))
			return false;
	}

	__try
	{
		for (int side = 0; side < LateDefence::kFighters; ++side)
			ReadFighter(static_cast<const uint8_t*>(charas[side]), readiness[side], out.fighters[side]);

		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

void Show(const uint8_t* chara, const LateDefence::Notice& notice)
{
	const uintptr_t function = CodeSignatures::Address(GameOffsets::kFnSetAttackNotice);
	const uint8_t side = At<uint8_t>(chara, GameOffsets::kCharaSideIndex);

	if (!IsAddressInGameModule(function) || side >= LateDefence::kFighters)
		return;

	char text[GameOffsets::kAttackNoticeText] = {};
	sprintf_s(text, "%s LATE %dF", notice.kind == LateDefence::Kind::Tech ? "TECH" : "BLOCK", notice.frames);

	void* const notices = reinterpret_cast<void*>(RvaToAddress(GameOffsets::kAttackNotices) +
		side * GameOffsets::kAttackNoticesStride);
	reinterpret_cast<SetNotice_t>(function)(notices, text, 0);
}

}

bool LateDefenceNotice::IsVisible()
{
	return g_modVals.lateDefence;
}

void LateDefenceNotice::SetVisible(bool visible)
{
	g_modVals.lateDefence = visible;
	Settings::SaveInt("Training", "LateDefence", visible ? 1 : 0);
}

void LateDefenceNotice::SampleFromGameThread()
{
	if (!g_modVals.lateDefence || g_modVals.streamerMode)
		return;

	if (!LateDefence::AppliesTo({ OnlineState::IsOnline(), GameState::IsPracticeBattle(), ReplayState::IsPlaying() }))
		return;

	void* const charas[LateDefence::kFighters] = { MemoryMap::GetCharaSlot(0), MemoryMap::GetCharaSlot(1) };
	LateDefence::Frame frame = {};

	if (charas[0] == nullptr || charas[1] == nullptr || !ReadFrame(charas, frame))
		return;

	if (!FrameAdvanced())
		return;

	frame.id = g_frame;
	g_history.Push(frame);

	for (int side = 0; side < LateDefence::kFighters; ++side)
	{
		const LateDefence::Notice notice = g_history.Check(side);

		if (notice.kind != LateDefence::Kind::None)
			Show(static_cast<const uint8_t*>(charas[side]), notice);
	}
}
