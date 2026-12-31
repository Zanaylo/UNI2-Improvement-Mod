#include "Game/Engine/GameOffsets.h"
#include "Game/Rulesets/Rules/EngineFunction.h"
#include "Game/Rulesets/Rules/EngineRules.h"
#include "Game/Rulesets/Rules/FieldAt.h"
#include "Game/Rulesets/Rules/KnockedOut.h"
#include "Game/Rulesets/Rules/RegisterCall.h"
#include "Game/Rulesets/Rules/WallRecoverRule.h"
#include "Hooks/GameHook.h"

namespace {

typedef void(__fastcall* BounceOnWallFn)(void* chara);
typedef void(__thiscall* CameraWallsFn)(void* camera, WallRecoverRule::Span* walls);
typedef bool(__fastcall* CheckVectorFlagFn)(void* chara, uint32_t flag);
typedef bool(__fastcall* QueryFn)(void* chara);
typedef void(__thiscall* SetMoveArgumentsFn)(void* chara, const int* arguments);

constexpr const char* kMoveName = "Mv_WallRecover";
constexpr int kEveryButton = 0xf;

struct Engine
{
	CameraWallsFn cameraWalls;
	CheckVectorFlagFn checkVectorFlag;
	QueryFn isAirborne;
	void* readHeldButton;
	void* setMove;
};

GameHook<BounceOnWallFn> g_bounceHook("BounceOnWall");
Engine g_engine = {};

bool FindEngine()
{
	return EngineFunction::Find(g_engine.cameraWalls, GameOffsets::kFnCameraWalls) &&
		EngineFunction::Find(g_engine.checkVectorFlag, GameOffsets::kFnCheckVectorFlag) &&
		EngineFunction::Find(g_engine.isAirborne, GameOffsets::kFnIsVectorAirborne) &&
		EngineFunction::Find(g_engine.readHeldButton, GameOffsets::kFnReadHeldButton) &&
		EngineFunction::Find(g_engine.setMove, GameOffsets::kFnSetMoveByName);
}

bool IsOnWall(void* chara)
{
	if (FieldAt<int>(chara, GameOffsets::kCharaObjectId) >= GameOffsets::kFirstEffectObject ||
		(FieldAt<uint8_t>(chara, GameOffsets::kCharaExistFlags) & GameOffsets::kExistIgnoresWalls) != 0 ||
		FieldAt<uint8_t>(chara, GameOffsets::kCharaWallsOff) != 0 ||
		!g_engine.checkVectorFlag(chara, GameOffsets::kVectorBouncesOnWall))
		return false;

	WallRecoverRule::Span walls = {};
	g_engine.cameraWalls(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kCameraObject)), &walls);

	return WallRecoverRule::Touches(FieldAt<int>(chara, GameOffsets::kPlayerDataBaseX) +
		FieldAt<int>(chara, GameOffsets::kPlayerDataOffsetX), walls);
}

WallRecoverRule::Victim Describe(void* chara)
{
	return {
		FieldAt<int>(chara, GameOffsets::kCharaHitVector) != 0,
		g_engine.isAirborne(chara),
		FieldAt<uint8_t>(chara, GameOffsets::kCharaWallRecoverAllowed) != 0,
		FieldAt<uint8_t>(chara, GameOffsets::kCharaHeld) != 0 || IsKnockedOut(chara),
		FieldAt<int16_t>(chara, GameOffsets::kPlayerDataHitstop)
	};
}

bool DummyRecovers(const void* chara)
{
	const uintptr_t slot = GameOffsets::kDummySettings +
		FieldAt<uint8_t>(chara, GameOffsets::kPlayerDataSideIndex) * GameOffsets::kDummySettingsStride;
	const void* const settings = *reinterpret_cast<const void**>(RvaToAddress(slot));

	return settings != nullptr && FieldAt<int>(settings, GameOffsets::kDummyWallRecover) != 0;
}

bool WantsToRecover(void* chara)
{
	if (FieldAt<uint8_t>(chara, GameOffsets::kPlayerDataInputHold) == GameOffsets::kControlledByDummy)
		return DummyRecovers(chara);

	if (FieldAt<uint8_t>(chara, GameOffsets::kPlayerDataUkemiTime) != 0)
		return true;

	int direction = 0;
	return RegisterCall(g_engine.readHeldButton, chara, reinterpret_cast<const void*>(kEveryButton), &direction) != 0;
}

bool Recover(void* chara)
{
	if (FieldAt<int>(chara, GameOffsets::kCharaHitVector) == 0 || !IsOnWall(chara) ||
		!WallRecoverRule::MayRecover(Describe(chara)))
		return false;

	FieldAt<uint8_t>(chara, GameOffsets::kCharaRecoverSeen) |= GameOffsets::kRecoverSeenBits;

	if (!WantsToRecover(chara) || RegisterCall(g_engine.setMove, chara, kMoveName, nullptr) == 0)
		return false;

	const int arguments[] = { 0, FieldAt<uint8_t>(chara, GameOffsets::kCharaStickDirection) };
	const auto methods = FieldAt<const SetMoveArgumentsFn*>(chara, 0);

	methods[GameOffsets::kCharaMethodSetMoveArguments](chara, arguments);
	return true;
}

void __fastcall HookedBounceOnWall(void* chara)
{
	if (!Recover(chara))
		g_bounceHook.Original()(chara);
}

}

bool EngineRules::SetWallRecover(bool active)
{
	if (active && !FindEngine())
		return false;

	return g_bounceHook.SwitchRva(GameOffsets::kFnBounceOnWall, &HookedBounceOnWall, active);
}
