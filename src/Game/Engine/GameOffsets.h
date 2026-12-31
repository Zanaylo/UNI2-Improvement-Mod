#pragma once

#include <cstddef>
#include <cstdint>

namespace GameOffsets
{
	constexpr uintptr_t kCharaStackBase = 0x5f2a94;
	constexpr uintptr_t kCharaStackTop = 0x5f2a98;
	constexpr uintptr_t kCharaStackEntry = 0x8;

	constexpr uintptr_t kPlayerDataVTable = 0x55369c;
	constexpr uintptr_t kPlayerDataSize = 0xbc0;

	constexpr uintptr_t kEffectVTable = 0x556ef4;

	constexpr uintptr_t kEffectArrayBase = 0x87d430;
	constexpr uintptr_t kEffectArrayStride = 0x7dc;
	constexpr int kEffectArrayCount = 0x7d0;

	constexpr uintptr_t kCharaArrayBase = 0xc65280;
	constexpr int kCharaArrayCount = 12;

	constexpr uintptr_t kCharaSlotActive = 0x7d8;
	constexpr uintptr_t kCharaObjectId = 0x8;

	constexpr uintptr_t kCharaExistFlags = 0x84;
	constexpr uint32_t kExistNoKasanariHantei = 0x100;
	constexpr uint32_t kExistNoKuraiHantei = 0x200;
	constexpr uint32_t kExistNoAttackHantei = 0x400;
	constexpr uint32_t kExistNoEtcHantei = 0x800;

	constexpr uintptr_t kCharaObjectType = 0xc;

	constexpr uintptr_t kPlayerDataKeyBufferHead = 0x914;
	constexpr uintptr_t kPlayerDataVectorBegin = 0x918;
	constexpr uintptr_t kPlayerDataVectorEnd = 0x91c;
	constexpr uintptr_t kPlayerDataVectorCapacity = 0x920;
	constexpr uintptr_t kPlayerDataKeyBufferCount = 0x924;
	constexpr uintptr_t kPlayerDataVectorStride = 0x20;

	constexpr uintptr_t kPlayerDataBaseX = 0x64;
	constexpr uintptr_t kPlayerDataBaseY = 0x68;
	constexpr uintptr_t kPlayerDataOffsetX = 0x70;
	constexpr uintptr_t kPlayerDataOffsetY = 0x74;
	constexpr uintptr_t kPlayerDataSpeedY = 0x124;
	constexpr uintptr_t kPlayerDataSecondSpeedY = 0x13c;

	constexpr uintptr_t kPlayerDataFacing = 0x644;
	constexpr uintptr_t kPlayerDataFacingAlt = 0x646;

	constexpr uintptr_t kScaleCommon = 0x569f4c;
	constexpr uintptr_t kScaleX = 0x569f38;
	constexpr uintptr_t kScaleY = 0x56a390;
	constexpr uintptr_t kScreenMatrix = 0x85d058;

	constexpr uintptr_t kCameraObject = 0x85cca0;
	constexpr uintptr_t kCameraQuakeList = 0x15c;
	constexpr uintptr_t kCameraView = 0x278;
	constexpr uintptr_t kCameraProjection = 0x2f8;
	constexpr uintptr_t kFnCameraQuake = 0x1356d0;

	constexpr uintptr_t kPlayerDataPattern = 0x1c;
	constexpr uintptr_t kPlayerDataFrameIndex = 0x20;
	constexpr uintptr_t kPlayerDataFrameFlag = 0x24;
	constexpr uint16_t kPatternGuardStand = 17;
	constexpr uint16_t kPatternGuardAir = 19;
	constexpr uintptr_t kPlayerDataFrameUpdate = 0x30;
	constexpr uintptr_t kPlayerDataMvCountFrame = 0x684;
	constexpr uintptr_t kPlayerDataMvFlagA = 0x67c;
	constexpr uintptr_t kPlayerDataMvFlagB = 0x67d;
	constexpr uintptr_t kPlayerDataMvValue = 0x680;

	constexpr uintptr_t kPlayerDataActionable = 0x448;

	constexpr uintptr_t kPlayerDataActionLock = 0x1cc;

	constexpr uintptr_t kPlayerDataActionKind = 0x6b8;
	constexpr uint32_t kActionKindTech = 0x01000010;

	constexpr uint32_t kActionKindTechAction = 0x10;

	constexpr uint32_t kActionKindCharaMove = 0x1;

	constexpr uint32_t kActionKindAnyMove = 0x1 | 0x2 | 0x20 | 0x40 | 0x80 | 0x200;

	constexpr uintptr_t kPlayerDataMoveCodeEx = 0x6b8;
	constexpr int kMoveCodeExCount = 8;

	constexpr uint32_t kMoveCode1Jump = 0x400000;

	constexpr uint32_t kMoveCode2FromAssault = 0x10;
	constexpr uint32_t kMoveCode2SystemAttack = 0x80000;
	constexpr uint32_t kMoveCode2EnemyAntenStop = 0x100000;

	constexpr uint32_t kMoveCode3Anten = 0x8000;

	constexpr uint32_t kMoveCode6SousaiMuteki = 0x1000;

	constexpr uint32_t kMoveCode7StdAssault = 0x1;
	constexpr uint32_t kMoveCode7AirAssault = 0x2;
	constexpr uint32_t kMoveCode7AssaultLimitAirAtk = 0x800 | 0x1000;
	constexpr uint32_t kMoveCode7Untechable = 0x400 | 0x4000;

	constexpr uintptr_t kPlayerDataCommand = 0x698;

	constexpr uint32_t kCommandDashForwardDouji = 0x50;
	constexpr uint32_t kCommandDashBackDouji = 0x51;

	constexpr uint32_t kCommandAssaultAir = 0x18d;
	constexpr uint32_t kCommandDashForward = 0x190;
	constexpr uint32_t kCommandDashBack = 0x191;
	constexpr uint32_t kCommandAssaultGround = 0x40e;

	constexpr uint32_t kCommandForwardShift = 0x40f;
	constexpr uint32_t kCommandJumpFirst = 0x41a;
	constexpr uint32_t kCommandJumpLast = 0x41c;

	constexpr uint32_t kCommandWalkForward = 0x655;
	constexpr uint32_t kCommandWalkBack = 0x656;

	constexpr uintptr_t kPlayerDataRunning = 0x67a;

	constexpr uintptr_t kPlayerDataAirJumpOK = 0x67b;
	constexpr uintptr_t kPlayerDataAirJumpCount = 0x679;

	constexpr uintptr_t kPlayerDataHitstop = 0x1de;
	constexpr uintptr_t kPlayerDataStunTimer = 0x228;

	constexpr uintptr_t kPlayerDataInReaction = 0x220;

	constexpr uintptr_t kPlayerDataUkemiTime = 0x218;

	constexpr uintptr_t kPlayerDataPendingHits = 0x308;
	constexpr uintptr_t kPlayerDataPendingHitSource = 0x30c;
	constexpr uintptr_t kPlayerDataPendingHitAttack = 0x310;
	constexpr uintptr_t kCharaGuardFlag = 0x48c;
	constexpr uintptr_t kCharaGuardFlagTime = 0x498;
	constexpr uint16_t kUkemiNone = 0xffff;

	constexpr uintptr_t kPlayerDataTechWindow = 0x21c;

	constexpr uintptr_t kPlayerDataShield = 0x1e6;
	constexpr uintptr_t kPlayerDataVGuardTime = 0x1e8;

	constexpr uintptr_t kPlayerDataShieldSuccess = 0x1e7;

	constexpr uintptr_t kCharaCounterState = 0x1fc;

	constexpr uintptr_t kPlayerDataArmorCount = 0x570;
	constexpr uintptr_t kPlayerDataArmorFlag = 0x564;

	constexpr uint32_t kInputButtonMask = 0x0000000fu;
	constexpr int kInputLeverShift = 24;

	constexpr uintptr_t kFnUpdatePlayerInput = 0x1431b0;

	constexpr uintptr_t kRecorderObject = 0x1d89db0;
	constexpr uintptr_t kRecorderLength = 0x10;

	constexpr uintptr_t kRecorderMode = 0x00;
	constexpr uintptr_t kRecorderRunning = 0x04;
	constexpr uintptr_t kRecorderSlot = 0x08;
	constexpr uintptr_t kRecorderCursor = 0x0c;
	constexpr uintptr_t kRecorderCapacity = 0x14;
	constexpr uintptr_t kRecorderStarted = 0x18;
	constexpr uintptr_t kRecorderLiveInput = 0x28;
	constexpr uintptr_t kRecorderOverran = 0x2c;
	constexpr uintptr_t kRecorderTake = 0x30;

	constexpr uint32_t kRecorderModeIdle = 0;
	constexpr uint32_t kRecorderModePlayback = 2;

	constexpr uintptr_t kPlayerDataInputHold = 0x6;
	constexpr uintptr_t kRecorderContainer = 0x1d799c0;
	constexpr uintptr_t kRecorderTakeTable = 0x28;
	constexpr uintptr_t kRecorderTakeStride = 0x60;
	constexpr uintptr_t kRecorderTakeStart = 0x58;

	constexpr uintptr_t kRecorderTakeLength = 0x5c;

	constexpr uintptr_t kRecorderSlotActive = 0x87ad10;

	constexpr uint32_t kRecorderSlotSpan = 0x1999;

	constexpr int kRecorderSlotFrames = 1499;
	constexpr uintptr_t kRecorderDataBase = 0x3e8;

	constexpr uint32_t kRecorderDataSize = 0x10000;

	constexpr int kRecorderSlotCount = 10;

	constexpr uintptr_t kPadRecordBase = 0x85d0f0;
	constexpr uintptr_t kPadRecordStride = 0x1f8;
	constexpr uintptr_t kPadRecordLever = 0x00;
	constexpr uintptr_t kPadRecordButtons = 0x04;
	constexpr uintptr_t kPadRecordRawLever = 0x34;
	constexpr size_t kPadRecordBytes = 0x38;
	constexpr int kPadRecordDepth = 9;
	constexpr uint32_t kPadRecordNeutral = 0x00ffff00;

	constexpr uintptr_t kFnApplyDummySettings = 0x1ac3b0;
	constexpr uintptr_t kDummyPlaybackType = 0x87aa2c;
	constexpr uintptr_t kDummyPlaybackPhase = 0x87ad80;

	constexpr uintptr_t kExternalInputFlag = 0x1d595ec;
	constexpr uintptr_t kExternalInputLever = 0x1d59564;
	constexpr uintptr_t kExternalInputButtons = 0x1d5956c;

	constexpr uintptr_t kFnGetPlayerInput = 0x13af00;

	constexpr uintptr_t kFnPackInput = 0x13a620;
	constexpr uintptr_t kFnStoreInput = 0x1431b0;
	constexpr uintptr_t kPlayerDataCurrentInput = 0x414;
	constexpr uintptr_t kPlayerDataInputBytes = 0x20;
	constexpr uintptr_t kPlayerDataLeverNumber = 0x41b;
	constexpr uintptr_t kPlayerDataSideIndex = 0x4;

	constexpr uintptr_t kBgPendingNumber = 0x657b80;
	constexpr uintptr_t kBgLoadedIndex = 0x5a3e60;

	constexpr uintptr_t kBgTrainingNumber = 0x87accc;
	constexpr uintptr_t kTrainingStageSaved = 0x5a8360;
	constexpr uintptr_t kTrainingStageLive = 0x444888c;

	constexpr uintptr_t kTrainingPick = 0x4448878;
	constexpr uintptr_t kTrainingPickReady = 0x44486db;
	constexpr uintptr_t kBattleBgmPick = 0x5a4320;

	constexpr uintptr_t kBgStageDrawn = 0x657e34;

	constexpr uintptr_t kFnLoadStageObjectPat = 0x2063b0;
	constexpr uintptr_t kFnFbxAnimeSample = 0x1bbd70;

	constexpr uintptr_t kFnStageSelectSetup = 0x469120;
	constexpr uint32_t kSceneStageSelect = 24;

	constexpr uintptr_t kStageSelectCursor = 0x14;
	constexpr uintptr_t kStageSelectShown = 0x18;
	constexpr uintptr_t kStageSelectSlide = 0x4c;
	constexpr uintptr_t kStageSelectSheet00 = 0xa4;
	constexpr uintptr_t kStageSelectSheet01 = 0xa8;

	constexpr uintptr_t kBgRecordTable = 0x657ca0;
	constexpr uintptr_t kBgSelectList = 0x6579a0;
	constexpr uintptr_t kBgSelectCount = 0x657b84;
	constexpr uintptr_t kBgRecordNameField = 0x20;
	constexpr uintptr_t kBgRecordSelectDisable = 0x60;
	constexpr uintptr_t kBgRecordRandomDisable = 0x64;
	constexpr uintptr_t kBgRecordVsDisable = 0x68;
	constexpr uintptr_t kBgRecordViewGrid = 0xec;
	constexpr int kBgRecordCount = 100;

	constexpr int kBgEmptyStage = 99;

	constexpr uintptr_t kFnStageRandomPick = 0x2482e0;
	constexpr uintptr_t kFnStageUnlocked = 0x11c020;
	constexpr uintptr_t kFnBlanchStage = 0x447cf0;
	constexpr uintptr_t kStageRandomHeld = 0x6550c0;
	constexpr uintptr_t kStageUnlockSwitch = 0x5f1e78;
	constexpr uintptr_t kStageUnlocks = 0x5bbcc6;
	constexpr uintptr_t kStageUnlocksAlternate = 0x5f1e79;
	constexpr uintptr_t kStageUnlockOffset = 0x40;
	constexpr uintptr_t kRandomIndex = 0x848d60;
	constexpr uintptr_t kRandomSlots = 0x848d64;
	constexpr uintptr_t kRandomDraws = 0x848e44;

	constexpr uintptr_t kBgClearColorImmediate = 0xce12a;
	constexpr uint32_t kBgClearColorDefault = 0xff006400;

	constexpr uintptr_t kFrameDisplayPointer = 0x87b4c4;
	constexpr uintptr_t kFrameDisplayStartup = 0x14;
	constexpr uintptr_t kFrameDisplayTotal = 0x18;

	constexpr uintptr_t kFrameDisplayAdvantage = 0x28;

	constexpr uintptr_t kPlayerDataMutekiA0 = 0x200;
	constexpr uintptr_t kPlayerDataMutekiB0 = 0x201;
	constexpr uintptr_t kPlayerDataMutekiA1 = 0x202;
	constexpr uintptr_t kPlayerDataMutekiB1 = 0x203;

	constexpr uintptr_t kPlayerDataHitCheckInvuln = 0x49c;
	constexpr uintptr_t kPlayerDataHitCheckInvulnTime = 0x4a8;
	constexpr uintptr_t kPlayerDataHitCheckAttack = 0x4ac;
	constexpr uintptr_t kPlayerDataHitCheckAttackTime = 0x4b8;

	constexpr uint32_t kHitCheckHead = 0x1;
	constexpr uint32_t kHitCheckBody = 0x2;
	constexpr uint32_t kHitCheckLegs = 0x4;
	constexpr uint32_t kHitCheckFireBall = 0x8;
	constexpr uint32_t kHitCheckThrow = 0x10;
	constexpr uint32_t kHitCheckAirDive = 0x40;
	constexpr uint32_t kHitCheckReverse = 0x80;
	constexpr uint32_t kHitCheckLightLegs = 0x100;
	constexpr uint32_t kHitCheckHitToDown = 0x200;

	constexpr uintptr_t kPlayerDataAtemiBox = 0x614;
	constexpr uintptr_t kPlayerDataAtemiTime = 0x620;

	constexpr int kEtcBoxFirst = 9;
	constexpr int kEtcBoxCount = 16;

	constexpr uintptr_t kPlayerDataHurtboxCount = 0x61;

	constexpr uintptr_t kContextStatusWord = 0xfc;
	constexpr uintptr_t kContextStatusA = 0xfe;
	constexpr uintptr_t kContextStatusB = 0xff;
	constexpr uintptr_t kContextStatusC = 0x100;
	constexpr uintptr_t kContextMvStatus = 0x101;

	constexpr uintptr_t kCharaOwner = 0x3f4;

	constexpr uintptr_t kPlayerDataPaletteTable = 0x660;

	constexpr uintptr_t kPlayerDataPaletteTableAlt = 0x768;
	constexpr uintptr_t kPaletteTableFirst = 0x58;
	constexpr uintptr_t kPaletteTableCurrent = 0x4;
	constexpr uintptr_t kPaletteOwnerColours = 0xc;
	constexpr uintptr_t kPaletteTableOverride = 0x40;
	constexpr uintptr_t kTintRequestPalette = 0x2c;
	constexpr uintptr_t kTintPaletteBeforeTable = 0x400;
	constexpr int kPaletteWrapperTexture = 0xc;
	constexpr int kPaletteSlots = 45;

	constexpr uintptr_t kDxTexVTable = 0x54e27c;

	constexpr uintptr_t kPlayerDataPaletteSlot = 0x7b0;

	constexpr uintptr_t kCharaObjectCount = 0x400;

	constexpr uintptr_t kCharaFrameObject = 0x654;

	constexpr uintptr_t kFrameObjectCounts = 0x114;
	constexpr uintptr_t kFrameObjectArrays = 0x118;

	constexpr uintptr_t kFrameObjectRecord = 0x10c;
	constexpr uintptr_t kCancelFlagsA = 0x0e;
	constexpr uintptr_t kCancelFlagsB = 0x0f;

	constexpr uintptr_t kFrameRecordStance = 0x0c;

	constexpr uintptr_t kFrameRecordInvulnKind = 0x0d;

	constexpr uintptr_t kPlayerDataPosStateValue = 0x470;
	constexpr uintptr_t kPlayerDataPosStateTime = 0x478;

	constexpr uint8_t kStatusStand = 0;
	constexpr uint8_t kStatusAir = 1;
	constexpr uint8_t kStatusCrouch = 2;

	constexpr uintptr_t kFrameObjectCancelFree = 0x11;
	constexpr uintptr_t kPlayerDataCancelOverride = 0x440;
	constexpr uintptr_t kPlayerDataCancelOverrideStride = 0x10;
	constexpr int kPlayerDataCancelOverrideCount = 2;

	constexpr uint8_t kCancelNever = 0;
	constexpr uint8_t kCancelOnHit = 1;
	constexpr uint8_t kCancelAlways = 2;
	constexpr uint8_t kCancelOnSuccessfulHit = 3;

	constexpr uintptr_t kPlayerDataCancelBoost = 0x460;
	constexpr uintptr_t kPlayerDataCancelBoostTime = 0x46c;
	constexpr uint8_t kCancelBoostNone = 0xff;

	constexpr uintptr_t kFnCheckCancelFree = 0x24a20;
	constexpr uintptr_t kCharaParamBlock = 0x65c;
	constexpr uintptr_t kParamArray = 0x9e4;

	constexpr uintptr_t kFnGetPP = 0x4985b0;
	constexpr uintptr_t kFnSetPP = 0x498560;
	constexpr uintptr_t kFnGetPlayerNo = 0x4992e0;
	constexpr uintptr_t kFnGetCharaNo = 0x4816d0;

	constexpr uintptr_t kCharaRecordBase = 0x8750ec;
	constexpr uintptr_t kCharaRecordStride = 0x2a88;

	constexpr uintptr_t kFnLoadCharaPalette = 0x1c9bd0;

	constexpr uintptr_t kFnSetEffectFloatParam = 0x15790;
	constexpr uintptr_t kFnSetEffectMatrixParam = 0x156f0;
	constexpr uintptr_t kEffectParamCursor = 0x602ff8;
	constexpr uintptr_t kEffectTintCallSite = 0x1541d;
	constexpr uintptr_t kFnCharaDraw = 0xbe140;
	constexpr uintptr_t kSeatWindowStart = 0x5a5930;

	constexpr uintptr_t kRecorderWatchRuntimeStart = 0x1d795d0;
	constexpr uintptr_t kRecorderWatchRuntimeEnd = 0x1d8a580;
	constexpr uintptr_t kRecorderWatchSettingsStart = 0x87a740;
	constexpr uintptr_t kRecorderWatchSettingsEnd = 0x87b940;
	constexpr uintptr_t kRecorderWatchCharaStart = kCharaArrayBase;
	constexpr uintptr_t kRecorderWatchCharaEnd = kCharaArrayBase + 2 * kPlayerDataSize;

	constexpr uintptr_t kFnIsPlayer = 0x481410;
	constexpr uintptr_t kFnGetFrameID = 0x497bd0;
	constexpr uintptr_t kFnGetPatternNum = 0x48b100;
	constexpr uintptr_t kFnGetFrameIDNum = 0x48b0d0;
	constexpr uintptr_t kFnGetPlayerMuteki = 0x488a30;
	constexpr uintptr_t kFnGetPlayerMutekiTimer = 0x488a60;
	constexpr uintptr_t kFnGetHanteiRect = 0x48b4e0;
	constexpr uintptr_t kFnGetScreenPosition = 0x499ca0;
	constexpr uintptr_t kFnGetPosition = 0x499d60;
	constexpr uintptr_t kFnIsTrainingBattle = 0x496ad0;
	constexpr uintptr_t kFnFrameProc = 0x496bb0;
	constexpr uintptr_t kFnPushCharaData = 0x481470;
	constexpr uintptr_t kFnPopCharaData = 0x481460;

	constexpr uintptr_t kComboRecordBase = 0x859ad8;
	constexpr uintptr_t kComboRecordStride = 0xd8;
	constexpr uintptr_t kComboRecordValid = 0x10;

	constexpr uintptr_t kComboHitCount = 0x28;
	constexpr uintptr_t kComboDamageTotal = 0x4c;
	constexpr uintptr_t kComboViewValue = 0x2c;
	constexpr uintptr_t kComboCandidateE = 0x3c;
	constexpr uintptr_t kComboTimer = 0x78;
	constexpr uintptr_t kComboMoveCount = 0x88;
	constexpr uintptr_t kCharaSideIndex = 0x434;

	constexpr uintptr_t kCharaStatusTable = 0x868;
	constexpr uintptr_t kStatusAttackRate = 0x8;
	constexpr uintptr_t kStatusHealthRatio = 0x24;
	constexpr uintptr_t kStatusGaugeLimit = 0x54;
	constexpr uintptr_t kCharaGaugeLimit = 0xbc;
	constexpr uintptr_t kFnFighterParameters = 0x1cd270;
	constexpr uintptr_t kStatusAttackRateTime = 0xe4;
	constexpr uintptr_t kStatusAttackRateMoveCount = 0xfc;
	constexpr uintptr_t kRateTableEntrySize = 8;

	constexpr uintptr_t kGrdGaugeBase = 0x874ce0;
	constexpr uintptr_t kGrdGaugeStride = 0x14c;
	constexpr uintptr_t kGrdGaugeBlocks = 0xf0;
	constexpr uintptr_t kGrdGaugePartial = 0xf4;
	constexpr uint32_t kGrdGaugeMaxBlocks = 12;

	constexpr uintptr_t kGrdCycleElapsed = 0x874fb0;
	constexpr uintptr_t kGrdCycleLength = 0x874fb8;
	constexpr int kGrdCycleUnitsPerFrame = 100;

	constexpr uintptr_t kPlayerDataHp = 0x8c;
	constexpr uintptr_t kPlayerDataHpTrailing = 0x90;
	constexpr uintptr_t kPlayerDataHpRecord = 0x868;
	constexpr uintptr_t kHpRecordFirstSegment = 0x10;
	constexpr int kHpRecordSegments = 5;

	constexpr uintptr_t kPlayerDataTintColour = 0x2fc;
	constexpr uintptr_t kPlayerDataTintTime = 0x300;
	constexpr uintptr_t kPlayerDataTintHold = 0x302;
	constexpr uintptr_t kPlayerDataTintIn = 0x304;
	constexpr uintptr_t kPlayerDataTintType = 0x306;
	constexpr uint8_t kCharaTintHold = 3;

	constexpr uintptr_t kBattleCockpit = 0x657ee0;
	constexpr uintptr_t kFnBattleCockpitDraw = 0x1241c0;
	constexpr uintptr_t kCockpitView = 0x4;
	constexpr uint32_t kCockpitViewShown = 0;
	constexpr uint32_t kCockpitViewHidden = 1;

	constexpr uintptr_t kDummyState = 0x1d89db0;
	constexpr uintptr_t kDummyStateB = 0x1d89db4;
	constexpr uintptr_t kDummyStateC = 0x1d89db8;

	constexpr uint32_t kDummyStateIdle = 0;
	constexpr uint32_t kDummyStateCapturing = 1;
	constexpr uint32_t kDummyStatePlaying = 2;

	constexpr uintptr_t kFnDummyPromote = 0x1abda0;

	constexpr uintptr_t kFnDummyActionDriver = 0x1ad710;

	constexpr uintptr_t kPlayerSideIndex = 0x5a5940;

	constexpr uintptr_t kTrainingSettingsBlock = 0x87a9c0;
	constexpr uint32_t kTrainingSettingsVersion = 5;
	constexpr uint32_t kTrainingSettingsBytes = 0x200;
	constexpr uintptr_t kTrainingBlockRestart = 0x08;
	constexpr uintptr_t kTrainingBlockAllRecovery = 0x40;
	constexpr uintptr_t kTrainingBlockThrowRecovery = 0x44;
	constexpr uintptr_t kTrainingBlockAirRecovery = 0x48;
	constexpr uintptr_t kTrainingBlockDownRecovery = 0x4c;
	constexpr uintptr_t kTrainingBlockQuickRecovery = 0x50;
	constexpr uintptr_t kTrainingBlockDummyRecType = 0x74;
	constexpr uintptr_t kTrainingLifeRefresh = 0x87a9dc;
	constexpr uintptr_t kTrainingBattleSpeed = 0x87ad38;
	constexpr uintptr_t kTrainingRestartActive = 0x87ad3c;
	constexpr uintptr_t kTrainingDummyRecReset = 0x87ad40;
	constexpr uintptr_t kTrainingVsMessage = 0x87ad5c;
	constexpr uintptr_t kTrainingQuickRestart = 0x87ad60;
	constexpr uintptr_t kTrainingExtraOption = 0x87ad64;
	constexpr uintptr_t kTrainingVsMessageLive = 0x5a5fc0;
	constexpr uintptr_t kTrainingVsMessageLiveStride = 0x6c;
	constexpr uintptr_t kLiveRecoveryAir = 0x5a5988;
	constexpr uintptr_t kLiveRecoveryDown = 0x5a598c;
	constexpr uintptr_t kLiveRecoveryThrow = 0x5a5990;
	constexpr uintptr_t kLiveRecoveryQuick = 0x5a5994;
	constexpr uintptr_t kEnemyStatus = 0x87a9cc;
	constexpr uint32_t kEnemyStatusController = 4;

	constexpr uintptr_t kFnInputDisplayRefresh = 0x1a6440;

	constexpr uintptr_t kTrainingHudRoot = 0x87b4b0;
	constexpr uintptr_t kHudInputDisplay = 0x10;

	constexpr uintptr_t kInputDisplayStride = 0xe0;
	constexpr uintptr_t kInputDisplayVisible = 0x10;
	constexpr uintptr_t kInputDisplayVisibleP1 = 0x10;
	constexpr uintptr_t kInputDisplayVisibleP2 = 0xf0;

	constexpr uint32_t kInputDisplayLocalSide = 2;
	constexpr uint32_t kInputDisplayOtherSide = 1;

	constexpr uintptr_t kInputDisplayOption = 0x87aa1c;

	constexpr uintptr_t kFnInputHistoryDraw = 0x1a6730;
	constexpr uintptr_t kInputHistoryHead = 0x04;
	constexpr uintptr_t kInputHistoryEntries = 0x0c;
	constexpr uintptr_t kInputHistoryRightSide = 0xcc;
	constexpr uintptr_t kInputHistoryTop = 0xd0;
	constexpr uintptr_t kInputHistoryRows = 0xd4;
	constexpr uintptr_t kInputHistoryWideCounts = 0xd8;
	constexpr size_t kInputHistoryBlockSize = 0xe0;
	constexpr int kInputHistoryRowPitch = 0x1c;
	constexpr int kInputHistoryLayer = 0x1cc;

	constexpr uintptr_t kFnFetchPad = 0x2035d0;
	constexpr size_t kPadInputSize = 0x3c;

	constexpr uintptr_t kFnFetchMenuInput = 0x203570;
	constexpr uintptr_t kFnFetchSharedMenuInput = 0x2031d0;
	constexpr uintptr_t kFnMenuInputConfirm = 0x2047b0;
	constexpr uintptr_t kFnMenuInputCancel = 0x204830;
	constexpr uintptr_t kMenuInputLever = 0x5;
	constexpr uintptr_t kMenuInputButtons = 0x8;
	constexpr int kMenuInputButtonCount = 0x10;
	constexpr uint8_t kMenuInputTriggered = 0x2;
	constexpr int kMenuButtonShortcut = 0;
	constexpr int kMenuButtonOpenMenu = 1;
	constexpr int kMenuButtonNextPage = 4;
	constexpr int kMenuButtonPreviousPage = 5;

	constexpr uintptr_t kFnTrainingMenuBuild = 0x1974f0;
	constexpr uintptr_t kFnTrainingMenuUpdate = 0x192c80;
	constexpr uintptr_t kFnTrainingMenuOpenPicker = 0x194a80;
	constexpr uintptr_t kFnTrainingMenuTurnPage = 0x194330;
	constexpr uintptr_t kFnTrainingMenuResetPage = 0x196460;
	constexpr uintptr_t kFnTrainingMenuClose = 0x195b80;
	constexpr uintptr_t kTrainingMenuResetAllReturn = 0x1934e8;
	constexpr uintptr_t kFnMenuPageDots = 0x192b30;
	constexpr uintptr_t kMenuPageDotsTrainingReturn = 0x191bf2;
	constexpr uintptr_t kFnMenuItemPush = 0x47b8c0;
	constexpr uintptr_t kFnMenuItemSetWord = 0x47bc40;
	constexpr uintptr_t kFnMenuItemSetInfo = 0x47bbd0;
	constexpr uintptr_t kFnVectorReallocate = 0xf100;
	constexpr uintptr_t kTrainingMenuInstance = 0x757fe4;
	constexpr uintptr_t kTrainingMenuLastPage = 0x87a9b4;
	constexpr uintptr_t kTrainingMenuLastScroll = 0x87a9b8;
	constexpr uintptr_t kTrainingMenuLastCursor = 0x87a9bc;
	constexpr uintptr_t kTrainingMenuBuilt = 0x04;
	constexpr uintptr_t kTrainingMenuPlayer = 0x10;
	constexpr uintptr_t kTrainingMenuScroll = 0x14;
	constexpr uintptr_t kTrainingMenuPageBase = 0x1c;
	constexpr uintptr_t kTrainingMenuStateLoadFlag = 0x28;
	constexpr uintptr_t kTrainingMenuWindowActive = 0x34;
	constexpr uintptr_t kTrainingMenuWindowShown = 0x3c;
	constexpr int kTrainingMenuActionSaveState = 2;
	constexpr int kTrainingMenuActionLoadState = 3;
	constexpr uintptr_t kTrainingMenuCursor = 0x6c;
	constexpr uintptr_t kTrainingMenuCursorShown = 0x70;
	constexpr uintptr_t kTrainingMenuPage = 0x74;
	constexpr uintptr_t kTrainingMenuPageShown = 0x78;
	constexpr uintptr_t kTrainingMenuPageAnim = 0x7c;
	constexpr uintptr_t kTrainingMenuPages = 0x84;
	constexpr uintptr_t kTrainingMenuTitles = 0xd8;
	constexpr uintptr_t kTrainingMenuSelectable = 0xe4;
	constexpr uintptr_t kTrainingMenuVectorStride = 0xc;
	constexpr int kTrainingMenuPageCount = 7;
	constexpr int kTrainingMenuFirstPageDelta = 0x64;
	constexpr int kMenuItemTypeTitle = -1;
	constexpr int kMenuItemTypeAction = 0;
	constexpr int kMenuItemTypeList = 1;
	constexpr int kMenuItemTypeGauge = 3;
	constexpr uint32_t kMenuItemDefaultColour = 0xffffffffu;

	constexpr uintptr_t kFnOptionRowsAllocate = 0x3f56c0;
	constexpr uintptr_t kFnOptionRowAdd = 0x3f55e0;
	constexpr uintptr_t kFnOptionChoiceAdd = 0x3f5500;
	constexpr uintptr_t kFnOptionBaseUpdate = 0x3f5d90;
	constexpr uintptr_t kFnOptionDisplayBuild = 0x3f9050;
	constexpr uintptr_t kFnOptionDisplayUpdate = 0x3f8f40;
	constexpr uintptr_t kFnOptionDisplayDefaults = 0x3f95b0;
	constexpr uintptr_t kFnOptionDisplayColour = 0x3f8eb0;
	constexpr uintptr_t kFnOptionDisplayDraw = 0x3f8f00;
	constexpr uintptr_t kOptionLayer = 0x14c;
	constexpr uintptr_t kOptionOpenScale = 0xc4;
	constexpr uintptr_t kOptionPanelCentreY = 0xe0;
	constexpr uintptr_t kOptionPanelHeight = 0xe8;
	constexpr uintptr_t kOptionTitle = 0x04;
	constexpr size_t kOptionTitleSize = 0x40;
	constexpr uintptr_t kOptionSubtitle = 0x44;
	constexpr uintptr_t kOptionRowCount = 0x8c;
	constexpr uintptr_t kOptionRows = 0x90;
	constexpr uintptr_t kOptionCursor = 0x94;
	constexpr size_t kOptionRowSize = 0x2a8;
	constexpr uintptr_t kOptionRowX = 0x00;
	constexpr uintptr_t kOptionRowY = 0x04;
	constexpr uintptr_t kOptionRowWord = 0x08;
	constexpr size_t kOptionRowWordSize = 0x40;
	constexpr uintptr_t kOptionRowInfo = 0x88;
	constexpr size_t kOptionRowInfoSize = 0x200;
	constexpr uintptr_t kOptionRowValue = 0x288;
	constexpr uintptr_t kOptionRowChoices = 0x28c;
	constexpr uintptr_t kOptionRowColours = 0x298;
	constexpr uintptr_t kOptionRowLocked = 0x2a4;
	constexpr int kOptionRowSpacing = 0x20;
	constexpr int kOptionActionGap = 8;
	constexpr int kOptionDisplayRows = 9;
	constexpr int kOptionDisplayResetRow = 7;
	constexpr int kOptionDisplayReturnRow = 8;
	constexpr uint32_t kOptionChangedColour = 0xff64ffffu;

	constexpr uintptr_t kFnQueueFill = 0xbbd10;
	constexpr uintptr_t kDrawQueue = 0x844fe0;
	constexpr uintptr_t kQueueFillTakeCall = 0x13;
	constexpr uintptr_t kFnQueueInitSprite = 0xac500;
	constexpr uintptr_t kFnQueuePush = 0xbc570;
	constexpr uintptr_t kQueueScales = 0x602ffe;
	constexpr uintptr_t kQueueScaleX = 0x654c80;
	constexpr uintptr_t kQueueScaleY = 0x654c7c;
	constexpr uintptr_t kFnTextLeft = 0xcc3f0;
	constexpr uintptr_t kFnTextCentre = 0xcc3b0;
	constexpr uintptr_t kFnTextRight = 0xcc370;
	constexpr uintptr_t kFontTable = 0x654d50;
	constexpr uintptr_t kFontIndex = 0x654d4c;
	constexpr uint32_t kFontCount = 8;
	constexpr uintptr_t kFontLineHeight = 0x44;
	constexpr uintptr_t kFontScaleX = 0x20124;
	constexpr uintptr_t kFontScaleY = 0x20128;
	constexpr int kFontFullScale = 100;
	constexpr uintptr_t kFnTrainingDamageInfoDraw = 0x1a51a0;
	constexpr int kTrainingInfoLayer = 0x11f;
	constexpr uintptr_t kFnTrainingPanelsUpdate = 0x1adff0;
	constexpr uintptr_t kRoundPhase = 0x657e80;
	constexpr uint32_t kRoundPhaseBeforeFight = 1;

	constexpr uintptr_t kMenuWords = 0x843cb0;
	constexpr int kMenuWordSelect = 94;
	constexpr int kMenuWordReturnToMenu = 24;
	constexpr int kMenuWordPageSelect = 11;

	constexpr int kMenuKeyUp = 0;
	constexpr int kMenuKeyRight = 1;
	constexpr int kMenuKeyDown = 2;
	constexpr int kMenuKeyLeft = 3;
	constexpr int kMenuKeyCancel = 4;
	constexpr int kMenuKeyConfirm = 5;
	constexpr int kMenuKeyShortcut = 6;
	constexpr int kMenuKeyOpenMenu = 7;
	constexpr int kMenuKeyNextPage = 8;
	constexpr int kMenuKeyPreviousPage = 9;
	constexpr int kMenuKeyCount = 14;

	constexpr uintptr_t kInputPadSlots = 0x5f23c4;
	constexpr uintptr_t kInputPadSlotP1 = 0x5f23c4;
	constexpr uintptr_t kInputPadSlotP2 = 0x5f23c8;
	constexpr uint32_t kInputPadSlotNone = 0xffffffffu;

	constexpr uintptr_t kFnAssignDummyPad = 0x1a4fa0;
	constexpr uintptr_t kFnReleaseDummyPad = 0x1a5150;

	constexpr uintptr_t kKeyboardBattleKeys = 0x5a8660;
	constexpr uintptr_t kKeyboardBattleStride = 14;
	constexpr uintptr_t kKeyboardExtraKeys = 0x5bd50a;
	constexpr uintptr_t kKeyboardExtraStride = 2;
	constexpr uintptr_t kKeyboardMenuKeys = 0x5a867c;
	constexpr uint32_t kKeyboardPort = 0;
	constexpr uintptr_t kKeyboardMenuStride = 16;
	constexpr uintptr_t kKeyboardSecondPlayer = 0x5a86a4;

	constexpr uintptr_t kFnSampleKeyboard = 0x4e2980;
	constexpr uintptr_t kKeyStateHeld = 0x5f8800;
	constexpr uintptr_t kKeyStateTrigger = 0x5f8920;
	constexpr uintptr_t kKeyStateRepeat = 0x5f8a40;
	constexpr uintptr_t kKeyStateReleased = 0x5f8ec0;
	constexpr size_t kKeyStateBytesPerPlayer = 0x90;
	constexpr size_t kKeyRepeatBytesPerPlayer = 0x240;

	constexpr uintptr_t kFnPadUpdate = 0x205610;
	constexpr uintptr_t kReplayArrayPointer = 0x843404;
	constexpr uintptr_t kReplayStagingArray = 0x1e91c04;
	constexpr uintptr_t kReplayStagingRecord = 0x1e8a178;
	constexpr uintptr_t kReplayPendingFlag = 0x1e91c00;
	constexpr uintptr_t kReplayTargetRecord = 0x1e91c08;
	constexpr uintptr_t kFnSaveReplay = 0x22d700;

	constexpr uintptr_t kReplayLoadObject = 0x1d89f18;
	constexpr uintptr_t kFnLoadReplayFile = 0x2182f0;
	constexpr uintptr_t kFnStartReplayPlayback = 0x2213b0;

	constexpr uintptr_t kFnResetInputLog = 0x210c10;
	constexpr uintptr_t kReplayInputLogA = 0x1d5a550;
	constexpr uintptr_t kReplayInputLogB = 0x1d5e6f0;
	constexpr uintptr_t kReplayTakeCountA = 0x1d5a560;
	constexpr uintptr_t kReplayTakeCountB = 0x1d5e700;
	constexpr uintptr_t kReplayLogFlag = 0x1d5a558;
	constexpr uintptr_t kReplayLogIndex = 0x1d5a55c;
	constexpr uintptr_t kFnSetLogName = 0x38dd0;
	constexpr uintptr_t kReplayLogFlagB = 0x1d5e6f8;
	constexpr uintptr_t kReplayLogIndexB = 0x1d5e6fc;

	constexpr uintptr_t kFnPlayReplayRecord = 0x415a00;
	constexpr uintptr_t kReplayHeaderCopy = 0x4448d60;

	constexpr uintptr_t kReplayPlaySource = 0x4448fd8;
	constexpr int kReplaySourceList = 0;
	constexpr int kReplaySourceNone = -1;

	constexpr uintptr_t kReplayTakeState = 0x1d89f10;
	constexpr uint32_t kReplayTakePlaying = 2;
	constexpr uint32_t kReplayTakeRecording = 1;

	constexpr uintptr_t kFnSerializeReplay = 0x218480;
	constexpr uintptr_t kFnFreeByteVector = 0x10260;
	constexpr uintptr_t kReplayRoundsBegin = 0xe8;
	constexpr uintptr_t kReplayRoundsEnd = 0xec;
	constexpr size_t kReplayRoundStride = 0xc2c;
	constexpr uintptr_t kReplayWinnerSide = 0x2c;

	constexpr uintptr_t kSceneId = 0x5a4a84;
	constexpr uintptr_t kSceneRequest = 0x776b64;
	constexpr uintptr_t kSceneRequestFlag = 0x5a4a8c;
	constexpr uintptr_t kSceneResultA = 0x5a58d0;
	constexpr uintptr_t kSceneResultB = 0x5a58d4;

	constexpr uint32_t kSceneBattle = 1;
	constexpr uint32_t kSceneBoot = 2;
	constexpr uint32_t kSceneMenu = 3;
	constexpr uint32_t kSceneCharaSelect = 24;
	constexpr uint32_t kSceneNetwork = 49;
	constexpr uint32_t kSceneMainMenu = 5;
	constexpr uint32_t kSceneReplayList = 46;
	constexpr uint32_t kSceneWinDemo = 12;

	constexpr uintptr_t kWinVoicePlayer = 0x5f0eb0;
	constexpr uintptr_t kWinVoiceStarted = 0x5f1b2c;
	constexpr uintptr_t kWinMessageType = 0x5f0e68;
	constexpr uintptr_t kWinMessageNumber = 0x5f0e6c;
	constexpr uintptr_t kWinMessageChara = 0x5f0de8;
	constexpr uintptr_t kVoicePlayerState = 0x8;
	constexpr uintptr_t kVoicePlayerFile = 0x1c;
	constexpr uintptr_t kVoiceFileMode = 0x1c;
	constexpr uintptr_t kVoiceFileBytesRead = 0x20;
	constexpr uintptr_t kVoiceFileSize = 0x28;
	constexpr uintptr_t kVoiceFileReadThread = 0x3c;
	constexpr uintptr_t kVoiceFileCancel = 0x4c;
	constexpr uint32_t kVoiceStateIdle = 0;
	constexpr uint32_t kVoiceStateStarting = 1;
	constexpr uint32_t kVoiceStatePlaying = 2;
	constexpr uint32_t kVoiceStateLoaded = 6;
	constexpr uint32_t kVoiceFileLoose = 0;
	constexpr uint32_t kVoiceFileArchive = 4;
	constexpr uint32_t kVoiceFileClosed = 5;

	constexpr uintptr_t kReplayListLoaded = 0x44488c5;
	constexpr uintptr_t kReplayListActive = 0x44488c6;
	constexpr uintptr_t kReplayListLeaving = 0x44488c7;
	constexpr uintptr_t kReplayListBuffer = 0x84340c;
	constexpr uintptr_t kReplayListCursor = 0x843410;
	constexpr uintptr_t kReplayRecordTable = 0x1eafecc;

	constexpr uintptr_t kFnResolvePersonaName = 0x2fa280;
	constexpr size_t kResolvedNameBytes = 0x40;
	constexpr uintptr_t kFnSetFallbackName = 0x38dd0;

	constexpr uintptr_t kFnDrawIrNumber = 0x38ea40;
	constexpr uintptr_t kSiteBattlePlateIr = 0x184b36;
	constexpr uintptr_t kSitePlayerCardIrText = 0x20aa30;
	constexpr uintptr_t kSiteStatsIrHeader = 0x3a8422;
	constexpr uintptr_t kSiteStatsIrHeaderAlt = 0x3a7f63;

	constexpr uintptr_t kFnCustomizeSanitise = 0x110f20;
	constexpr uintptr_t kAnnouncerTicked = 0x5ac917;
	constexpr uintptr_t kAnnouncerExcluded = kStageUnlocks;

	constexpr uintptr_t kFnSetRoomRows = 0x2eaac0;
	constexpr uintptr_t kFnRoomMemberWrite = 0x1ecd60;
	constexpr uintptr_t kFnRoomMemberRead = 0x1ecbc0;
	constexpr uintptr_t kRoomMemberCharacter = 0x4;
	constexpr uintptr_t kRoomMemberColour = 0x8;
	constexpr uintptr_t kRoomMemberRecords = 0x1d557f8;
	constexpr uintptr_t kRoomMatchRecords = 0x1d561c0;
	constexpr int kRoomMatchSides = 2;
	constexpr size_t kRoomMemberRecordStride = 0x60;
	constexpr uintptr_t kRoomMemberStage = 0x24;
	constexpr uintptr_t kRoomMemberExtra = 0x34;
	constexpr uintptr_t kCharacterNumbers = 0x8748ac;
	constexpr uintptr_t kCharacterTable = 0x859380;
	constexpr uintptr_t kCharacterTableFirst = 0x4;
	constexpr uintptr_t kCharacterTableLast = 0x8;
	constexpr uintptr_t kCharacterGridColumns = 0x338;
	constexpr uintptr_t kCharacterGridRows = 0x33c;
	constexpr uintptr_t kCharacterGrid = 0x340;
	constexpr uint32_t kCharacterGridRowStride = 0xc;
	constexpr uint32_t kCharacterRowStride = 0xc4;
	constexpr uintptr_t kCharacterRowUnselect = 0x6c;
	constexpr size_t kRoomRowStride = 0x220;
	constexpr size_t kRoomRowName = 0x8;
	constexpr size_t kRoomRowNameSize = 0x10;
	constexpr size_t kRoomRowNameCapacity = 0x14;

	constexpr uintptr_t kPlayerInfoObjects = 0x1d5a550;
	constexpr size_t kPlayerInfoStride = 0x41a0;
	constexpr uintptr_t kPlayerInfoAbsent = 0x0c;
	constexpr uintptr_t kPlayerInfoTitle = 0x90;
	constexpr uintptr_t kPlayerInfoHasId = 0x4120;
	constexpr uintptr_t kPlayerInfoSteamId = 0x4128;

	constexpr uintptr_t kInputBlockCount = 0x7762f0;
	constexpr uintptr_t kInputBlockLevel = 0x7762f4;
	constexpr uintptr_t kInputBlockStack = 0x776300;
	constexpr uintptr_t kFnPushInputBlock = 0x203400;
	constexpr uintptr_t kFnPopInputBlock = 0x203390;
	constexpr uintptr_t kFnFindOldestReplay = 0x22bb40;
	constexpr uintptr_t kPadPortState = 0x776410;
	constexpr size_t kPadPortStateStride = 0x18;

	constexpr uintptr_t kPadPortIsKeyboard = 0x776400;
	constexpr int kKeyboardPlayerCount = 2;

	constexpr uintptr_t kDummyActionMode = 0x87ad88;
	constexpr uint32_t kDummyActionModeReversal = 1;

	constexpr uintptr_t kReversalMoves = 0x87acd4;
	constexpr uintptr_t kReversalEnabled = 0x87ace8;
	constexpr int kReversalSlotCount = 5;

	constexpr uintptr_t kReversalDelays = 0x87acfc;
	constexpr uintptr_t kGuardReversalMoves = 0x87ad8c;
	constexpr uintptr_t kGuardReversalEnabled = 0x87ada0;
	constexpr uintptr_t kGuardReversalDelays = 0x87adb4;
	constexpr uintptr_t kReversalOwners = 0x87ade0;
	constexpr uintptr_t kReversalMoveNames = 0x87adf4;
	constexpr uintptr_t kGuardReversalOwners = 0x87ae88;
	constexpr uintptr_t kGuardReversalMoveNames = 0x87ae9c;

	constexpr uintptr_t kDummyActionSetting = 0x87aa2c;
	constexpr uint32_t kDummyActionReplay = 1;

	constexpr uintptr_t kDummyRecordingStartTiming = 0x87aa30;

	constexpr uintptr_t kBattleObject = 0x85cc90;
	constexpr uintptr_t kFnSetStopTime = 0x133380;
	constexpr uintptr_t kFnFrameUpdate = 0x126660;

	constexpr uintptr_t kFnBattleLogic = 0x1437d0;
	constexpr uintptr_t kFnEntityUpdate = 0x140800;
	constexpr uintptr_t kFnSetAttackNotice = 0x14fcc0;
	constexpr uintptr_t kAttackNotices = 0x859730;
	constexpr uintptr_t kAttackNoticesStride = 0x1d4;
	constexpr int kAttackNoticeText = 16;
	constexpr uintptr_t kBattleUpdateReturnSite = 0x141f25;

	constexpr uintptr_t kFnPlayerDataDestructor = 0x14a080;
	constexpr uintptr_t kFrameCounterA = 0x5a58c4;
	constexpr uintptr_t kFrameCounterB = 0x5a58c8;

	constexpr uintptr_t kBattleMode = 0x5a5948;
	constexpr uintptr_t kSubMode = 0x5a594c;
	constexpr uint32_t kBattleModeNetworkMenu = 0;
	constexpr int32_t kSubModeNone = -1;

	constexpr uintptr_t kVersionString = 0x55cd74;

	constexpr uintptr_t kFnMessageLoop = 0x4e5cc0;
	constexpr uintptr_t kFnGameThread = 0x4e34e0;
	constexpr uintptr_t kSiteGameThreadSleepReturn = 0x4e353f;
	constexpr uintptr_t kSitePostPresentSleepReturn = 0x4de797;
	constexpr uintptr_t kFnRunFrame = 0x4ddad0;
	constexpr uintptr_t kFreeImport = 0x52d418;
	constexpr uintptr_t kFnSoundBufferIsPlaying = 0x018230;
	constexpr uintptr_t kFnCgFreeBuffers = 0x0aa2d0;
	constexpr uintptr_t kFnCgFreeResources = 0x0aa330;
	constexpr uintptr_t kSiteCgFreeBuffersImport = 0x0aa2d5;
	constexpr uintptr_t kSiteCgFreeResourcesImport = 0x0aa35f;
	constexpr uintptr_t kFnMenuInputStep = 0x203ff0;
	constexpr uintptr_t kSiteMenuInputHoldInc = 0x204181;
	constexpr uintptr_t kFnPaniFrameStep = 0x207600;
	constexpr uintptr_t kSitePaniFrameStepPeriod = 0x207619;
	constexpr uintptr_t kReplaySkipFrame = 0x657952;
	constexpr uintptr_t kReplayAssist = 0x1d89de8;
	constexpr uintptr_t kReplayAssistActive = 0x0;
	constexpr uintptr_t kReplayAssistPlus = 0x1;
	constexpr uintptr_t kReplayAssistStandby = 0xc;
	constexpr uintptr_t kReplayAssistNeedsLoad = 0xd;
	constexpr uintptr_t kReplayAssistSnapshot = 0x1e8a0f0;
	constexpr uintptr_t kReplaySeek = 0x1d8a070;
	constexpr uintptr_t kReplaySeekFrame = 0x4;
	constexpr uintptr_t kReplaySeekBuffer = 0x10;
	constexpr uintptr_t kReplaySeekCopying = 0x1000d4;
	constexpr uintptr_t kFnReplayAssistDraw = 0x217310;
	constexpr uintptr_t kFnReplayAssistRestart = 0x217a50;
	constexpr uintptr_t kFnReplayLoadSnapshot = 0x21f180;
	constexpr uintptr_t kFnReplayStoreCursors = 0x21f990;
	constexpr uintptr_t kReplayPaused = 0x1e8a084;
	constexpr uintptr_t kReplayFastForwardBlock = 0x1e8a146;
	constexpr uintptr_t kReplayFastForward = 0x1e8a147;
	constexpr uintptr_t kFnWindowProc = 0x4e4df0;
	constexpr uintptr_t kFnPresent = 0xafd20;
	constexpr uintptr_t kFnDeviceReset = 0xb1210;
	constexpr uintptr_t kFnRestoreDevice = 0x4dcc80;
	constexpr uintptr_t kFnHan6DrawObject = 0x0bdc10;
	constexpr uintptr_t kHan6DrawObjectUnwind = 0x507878;
	constexpr uintptr_t kFnHan6DrawLayer = 0x0bd700;
	constexpr uintptr_t kFnHan6DrawPart = 0x0bff20;
	constexpr uintptr_t kHan6DrawPartUnwind = 0x50792b;
	constexpr uintptr_t kSecurityCookie = 0x5a3bdc;
	constexpr uintptr_t kFnSpriteBatchFlush = 0x010e50;
	constexpr uintptr_t kSpriteBatcher = 0x43e37cc;
	constexpr uintptr_t kEffectBindings = 0x844d30;
	constexpr uintptr_t kFnSpriteBatchAppend = 0x010be0;
	constexpr uintptr_t kSpriteBlendTable = 0x5a3c60;
	constexpr uintptr_t kSpriteFilterTable = 0x5a3c20;

	constexpr uintptr_t kFnFrameWait = 0xdc0b0;
	constexpr uintptr_t kFrameWaitHasQpc = 0x848e48;
	constexpr uintptr_t kFrameWaitFrozenNow = 0x848e58;
	constexpr uintptr_t kFrameWaitFrequency = 0x848e50;
	constexpr uintptr_t kFrameWaitStart = 0x848e68;
	constexpr uintptr_t kFrameWaitSkipOnce = 0x6550cc;
	constexpr uintptr_t kSiteFrameWaitSkipOnceRead = 0xdc1e7;
	constexpr uintptr_t kSiteFrameWaitSkipOnceClear = 0xdc37a;
	constexpr uintptr_t kFrameWaitPassCallback = 0x6550d8;
	constexpr uintptr_t kFramePeriodSeconds = 0x569f58;
	constexpr uintptr_t kSiteFrameWaitHasQpcRead = 0xdc0ca;
	constexpr uintptr_t kSiteFrameWaitFrozenRead = 0xdc0f2;
	constexpr uintptr_t kSiteFrameWaitPeriodRead = 0xdc199;
	constexpr uintptr_t kSiteFrameWaitPassCallbackRead = 0xdc205;
	constexpr uintptr_t kSiteFrameWaitLoopStartRead = 0xdc244;
	constexpr uintptr_t kSiteFrameWaitStartWrite = 0xdc3a7;

	constexpr uintptr_t kRenderPhysicalWidth = 0x5a46b4;
	constexpr uintptr_t kRenderPhysicalHeight = 0x5a46b8;
	constexpr uintptr_t kRenderVirtualWidth = 0x5a46cc;
	constexpr uintptr_t kRenderVirtualHeight = 0x5a46d0;
	constexpr uintptr_t kRenderTargetMain = 0x5a46a4;
	constexpr uintptr_t kRenderTargetArray = 0x5a46a8;
	constexpr uintptr_t kRenderTargetExtra = 0x5a46c8;

	constexpr uintptr_t kRenderSizeWidthWrites[] = { 0x4df493, 0xd3dc7 };
	constexpr uintptr_t kRenderSizeHeightWrites[] = { 0x4df49d, 0xd3dd1 };
	constexpr uintptr_t kRenderSizeWidthLiterals[] = { 0x4df4b2, 0x4df4de };
	constexpr uintptr_t kRenderSizeHeightLiterals[] = { 0x4df4c2, 0x4df4d9 };

	constexpr uintptr_t kRenderVirtualCopyBlock = 0x4df590;
	constexpr int kRenderVirtualCopyBlockLength = 20;

	constexpr uintptr_t kReferenceHalfWidthLiteral = 0x56a33c;
	constexpr uintptr_t kReferenceHalfHeightLiteral = 0x56a304;

	constexpr uintptr_t kCameraHalfWidth = 0x85cf04;
	constexpr uintptr_t kCameraHalfHeight = 0x85cf08;
	constexpr uintptr_t kCameraRcpHalfWidth = 0x85cf0c;
	constexpr uintptr_t kCameraRcpHalfHeight = 0x85cf10;

	constexpr uintptr_t kReferenceHalfWidth[] = { 0x569f38, 0x56a38c };
	constexpr uintptr_t kReferenceHalfHeight[] = { 0x569f40, 0x56a390 };

	constexpr uintptr_t kRenderProjectionWidthOperand = 0x11bab4;
	constexpr uintptr_t kRenderProjectionHeightOperand = 0x11baa1;
	constexpr uintptr_t kRenderDestWidthOperands[] = { 0x24178f, 0x2417d1, 0x243e64, 0x243e99 };
	constexpr uintptr_t kRenderDestHeightOperands[] = { 0x241787, 0x2417cb, 0x243e5e, 0x243e93 };
	constexpr uintptr_t kRenderBackBufferDestWidthOperands[] = { 0x4de49e, 0x4e01a5 };
	constexpr uintptr_t kRenderBackBufferDestHeightOperands[] = { 0x4de498, 0x4e019f };
	constexpr uintptr_t kRenderBackBufferSourceWidthOperands[] = { 0x4de48e, 0x4e0195 };
	constexpr uintptr_t kRenderBackBufferSourceHeightOperands[] = { 0x4de488, 0x4e018f };
	constexpr uintptr_t kRenderSwappedDestWidthOperands[] = { 0x4460d2, 0x45c3f5 };
	constexpr uintptr_t kRenderSwappedDestHeightOperands[] = { 0x4460cc, 0x45c3ef };
	constexpr uintptr_t kRenderSwappedSourceWidthOperands[] = { 0x4460c2, 0x45c3e5 };
	constexpr uintptr_t kRenderSwappedSourceHeightOperands[] = { 0x4460bc, 0x45c3df };
	constexpr uintptr_t kDrawScaleEnabled = 0x602ffe;
	constexpr uintptr_t kDrawScaleX = 0x654c80;
	constexpr uintptr_t kDrawScaleY = 0x654c7c;

	constexpr uintptr_t kFnCreateRenderTexture = 0xada60;
	constexpr uintptr_t kFnSetMultiSample = 0xad5f0;

	constexpr uintptr_t kDisplayUseVSync = 0x443907c;
	constexpr uintptr_t kDisplayResolutionType = 0x4439088;
	constexpr uintptr_t kDisplayFullScreen = 0x443908c;
	constexpr uintptr_t kDisplayAntialias = 0x4439090;
	constexpr uintptr_t kDisplayCharacterQualityUp = 0x443909c;

	constexpr uintptr_t kD3dObject = 0x601c18;
	constexpr uintptr_t kD3dDevice = 0x04;
	constexpr uintptr_t kD3dPresentParameters = 0x5c4;
	constexpr uintptr_t kD3dDeviceLost = 0x724;

	constexpr uintptr_t kWindowHasFocus = 0x5f9316;
	constexpr uintptr_t kWindowHandle = 0x654490;

	constexpr uintptr_t kPostFrameSleepMs = 0x5a3e18;
	constexpr uintptr_t kMessageLoopSleepPush = 0x4e5e4c;
	constexpr uintptr_t kFrameBudgetAccumulator = 0x6550dc;

	constexpr uintptr_t kSaveNeededFlag = 0x5a85a4;
	constexpr uintptr_t kSaveRequest = 0x5a85a8;
	constexpr uintptr_t kSaveBuffer = 0x5a85ac;
	constexpr uintptr_t kSaveBusy = 0x5a85b8;
	constexpr uintptr_t kSaveState = 0x5a85c0;
	constexpr uintptr_t kSaveTask = 0x5a85c4;
	constexpr uintptr_t kSaveTaskMode = 0xbc;
	constexpr uintptr_t kSaveEnabled = 0x5a861e;
	constexpr uintptr_t kSaveHeader = 0x5a85e0;
	constexpr uintptr_t kSaveTotalSize = 0x5a85fc;

	constexpr uint32_t kSaveFileSize = 0x7d805;

	constexpr uintptr_t kFnSaveNow = 0x2289d0;
	constexpr uintptr_t kFnSavePump = 0x228a90;

	constexpr uintptr_t kFnBgmPlay = 0xd6f50;
	constexpr uintptr_t kFnBgmStop = 0xd6d40;
	constexpr uintptr_t kFnSetSearchPath = 0xb8f80;
	constexpr uintptr_t kSearchPathBase = 0x44410c0;
	constexpr size_t kSearchPathStride = 0x104;
	constexpr int kSearchPathCount = 4;
	constexpr uintptr_t kSearchPathEnabled = 0x5a469c;
	constexpr uintptr_t kSearchPathGateWrite[2] = { 0x447612, 0x447964 };
	constexpr size_t kSearchPathGateWriteSize = 5;

	constexpr uintptr_t kFnMinGuaranteedDamage = 0x12e9a0;
	constexpr uintptr_t kSiteFrameAdvanceExit = 0x141300;
	constexpr uintptr_t kSiteSecondCommandPass = 0x143c72;
	constexpr uintptr_t kFnFinishTurn = 0x16fbd0;
	constexpr uintptr_t kSiteCycleTieFirst = 0x179f49;
	constexpr uintptr_t kSiteCycleTieSecond = 0x179f67;
	constexpr uintptr_t kSiteCounterStop = 0x139249;
	constexpr uintptr_t kFnBounceOnWall = 0x13ed20;
	constexpr uintptr_t kSiteWallTouch = 0x13ee1e;
	constexpr uintptr_t kFnCheckKnockout = 0x18c270;
	constexpr uintptr_t kRoundResultPhase = 0x87a610;
	constexpr uintptr_t kRoundResultHeld = 0x87a65c;
	constexpr uintptr_t kSiteRecoverForward = 0x131676;
	constexpr uintptr_t kSiteRecoverBack = 0x13168a;
	constexpr uintptr_t kSiteSpeedCapStop = 0x144a57;
	constexpr uintptr_t kSiteJumpLength = 0x16b075;
	constexpr uintptr_t kFnCameraWalls = 0x1372e0;
	constexpr uintptr_t kFnCheckVectorFlag = 0x130a20;
	constexpr uintptr_t kFnIsVectorAirborne = 0x260b0;
	constexpr uintptr_t kFnReadHeldButton = 0x131a10;
	constexpr uintptr_t kFnSetMoveByName = 0x140a10;
	constexpr uint32_t kVectorBouncesOnWall = 0x1;
	constexpr int kFirstEffectObject = 0xf0;
	constexpr uint8_t kExistIgnoresWalls = 0x2;
	constexpr size_t kCharaHeld = 0x78;
	constexpr size_t kCharaRecoverSeen = 0x20e;
	constexpr uint8_t kRecoverSeenBits = 0x3;
	constexpr size_t kCharaWallRecoverAllowed = 0x212;
	constexpr size_t kCharaHitVector = 0x234;
	constexpr size_t kCharaStickDirection = 0x417;
	constexpr size_t kCharaWallsOff = 0x648;
	constexpr size_t kCharaMethodSetMoveArguments = 0x18 / sizeof(void*);
	constexpr size_t kParamKnockedOut = 0x904;
	constexpr uint8_t kControlledByDummy = 1;
	constexpr uintptr_t kDummySettings = 0x8748d0;
	constexpr size_t kDummySettingsStride = 0x58;
	constexpr size_t kDummyWallRecover = 0x90;
	constexpr uintptr_t kSiteRetreatLoss = 0x48de2c;
	constexpr uintptr_t kSitePushGrd = 0x48de98;
	constexpr uintptr_t kSiteSameSpotPush = 0x15aa48;
	constexpr uintptr_t kSiteSameSpotFacing = 0x141f84;
	constexpr uintptr_t kSiteSharedGuard = 0x162ece;
	constexpr uintptr_t kSiteSharedDamage = 0x1637e6;
	constexpr uintptr_t kFnCanAct = 0x142580;
	constexpr uintptr_t kFnReadCommands = 0x142a00;
	constexpr uintptr_t kFnCommitMove = 0x142cb0;
	constexpr size_t kCharaLastAttacker = 0x3d8;
	constexpr uintptr_t kFnMatchCommand = 0x26a00;
	constexpr uintptr_t kInputRingEntries = 0x4;
	constexpr uintptr_t kCommandCells = 0x4;
	constexpr uintptr_t kCommandCellsEnd = 0x8;
	constexpr uintptr_t kRotationCommands = 0x5a5aa0;
	constexpr uintptr_t kRotationSetStride = 0x180;
	constexpr uintptr_t kRotationStride = 0x30;
	constexpr uintptr_t kSiteLeastDamage = 0x12ed4a;
	constexpr uintptr_t kSiteStageWidthAtLoad = 0x11b7df;
	constexpr uintptr_t kSiteStageWidth[3] = { 0x2411ed, 0x2434b2, 0x43847d };
	constexpr uintptr_t kCharaHoseiMin = 0x21e;
	constexpr uintptr_t kCharaHoseiBaseMin = 0x21f;

	constexpr uintptr_t kFnLoadBattleScript = 0x4a6cd0;
	constexpr uintptr_t kBattleScriptContext = 0x4401008;
	constexpr uintptr_t kBattleInitPath = 0x562038;
	constexpr uintptr_t kBattleInitRoot = 0x56206c;
	constexpr uintptr_t kBattleStdPath = 0x562054;
	constexpr uintptr_t kBattleStdRoot = 0x562078;
	constexpr uintptr_t kComBasePath = 0x554564;
	constexpr uintptr_t kComBaseRoot = 0x554578;

	constexpr uintptr_t kFnReloadBattleScripts = 0x4dcb00;
	constexpr uintptr_t kFnLoadVectorTable = 0x129260;
	constexpr uintptr_t kFnLoadBattleInfo = 0x12fd90;
	constexpr uintptr_t kFnLoadCommandLists = 0x46fac0;
	constexpr uintptr_t kFnNameCommandLists = 0x46f900;
	constexpr uintptr_t kBattleVmCreated = 0x4401004;
	constexpr uintptr_t kVectorTable = 0x657e70;
	constexpr uintptr_t kRunningResourceThread = 0x843cc8;
	constexpr uintptr_t kResourceThreadHandle = 0xc;
	constexpr size_t kVectorSetAt = 0x4;
	constexpr size_t kVectorRecordsBeginAt = 0x10;
	constexpr size_t kVectorRecordsEndAt = 0x14;
	constexpr size_t kVectorRecordStride = 0x94;
	constexpr size_t kVectorOnCounter = 0x30;
	constexpr size_t kVectorOnRepeat = 0x34;

	constexpr uintptr_t kFnResolveHit = 0x137eb0;
	constexpr size_t kHitStance = 0x4;
	constexpr size_t kHitCounter = 0x2c;
	constexpr size_t kAttackReactions = 0x6;
	constexpr size_t kAttackReactionStride = 0x8;
	constexpr size_t kAttackFlags = 0x38;
	constexpr size_t kAttackCorrection = 0x2c;
	constexpr size_t kAttackCorrectionKind = 0x2d;
	constexpr uint8_t kAttackCorrectionMultiplies = 1;
	constexpr size_t kAttackStarter = 0x2e;
	constexpr size_t kAttackDamage = 0x3c;
	constexpr size_t kAttackMeter = 0x40;
	constexpr size_t kAttackHeaderBytes = 0x48;
	constexpr size_t kParamUsedAttacks = 0x8d4;

	constexpr uintptr_t kFnGainMeter = 0x139420;
	constexpr size_t kHitDamageDealt = 0x4c;
	constexpr int kCharaMethodStatus = 9;
	constexpr size_t kStatusSwingMeter = 0x44;
	constexpr size_t kStatusMeterByAction = 0x108;
	constexpr size_t kStatusMeterActionStride = 0x14;
	constexpr int kStatusMeterActions = 32;

	constexpr uintptr_t kSiteHitCounterLimit = 0x156d32;
	constexpr uintptr_t kFnCorrectHit = 0x1591e0;
	constexpr uintptr_t kFnBoundCorrectCalc = 0x495970;
	constexpr size_t kCharaHitWeight = 0x2e8;
	constexpr size_t kCharaComboValue = 0x2ea;

	constexpr uintptr_t kFnCorrectDamage = 0x12ef80;
	constexpr size_t kDamageAttacker = 0x4;
	constexpr size_t kDamageRaw = 0xc;
	constexpr size_t kDamageMinimumPercent = 0x10;
	constexpr size_t kDamageRepeatPercent = 0x14;
	constexpr size_t kDamageFlags = 0x34;

	constexpr uintptr_t kFnCockpitDrawPiece = 0x176cf0;
	constexpr uintptr_t kFnCockpitDrawColoredPiece = 0x176c90;
	constexpr uintptr_t kFnCockpitDrawEnergyPiece = 0x176700;
	constexpr uintptr_t kFnBulletGaugeDraw = 0x177ec0;
	constexpr uintptr_t kBulletGaugeOffsetY = 0x14;
	constexpr uintptr_t kSiteEnergyLabels = 0x175dec;
	constexpr size_t kEnergyLabelLeftAt = 0xf;
	constexpr size_t kEnergyLabelRightAt = 0x40;

	constexpr uintptr_t kFnBgmCurrent = 0xd6f00;
	constexpr uintptr_t kFnBgmStart = 0xd6e50;
	constexpr uintptr_t kFnBgmPause = 0xd6dc0;
	constexpr uintptr_t kBgmState = 0x6550c4;
	constexpr uintptr_t kBgmLoadedFlag = 0x654fa8;
	constexpr uintptr_t kFnBgmSelectable = 0x112f00;
	constexpr uintptr_t kFnBgmSelectBuild = 0x384be0;
	constexpr uintptr_t kSiteBgmSelectSections = 0x3850c6;
	constexpr int kBgmSelectStockSections = 100;
	constexpr uintptr_t kBgmSelectBuilt = 0x83b010;
	constexpr uintptr_t kBgmCurrentId = 0x5a3e14;
	constexpr uintptr_t kBgmPlayer = 0x654fb0;
	constexpr uintptr_t kBgmSuppressed = 0x65503c;
	constexpr int kBgmNetworkMenu = 41;
	constexpr uintptr_t kBgmTableBase = 0x845250;
	constexpr size_t kBgmTableStride = 0x40;
	constexpr int kBgmSlotCount = 200;
	constexpr uintptr_t kBgmSource = 0x00;
	constexpr uintptr_t kBgmPresent = 0x04;
	constexpr uintptr_t kBgmIsLoop = 0x08;
	constexpr uintptr_t kBgmLoopPos = 0x10;
	constexpr uintptr_t kBgmVolume = 0x18;
	constexpr uintptr_t kBgmNoRecording = 0x1c;
	constexpr uintptr_t kBgmFile = 0x20;
	constexpr int kBgmFileMax = 32;

	constexpr uintptr_t kBgmTrackVolume = 0x5a3e08;
	constexpr uintptr_t kBgmBaseVolume = 0x5a3e0c;
	constexpr uintptr_t kFnBgmSetVolume = 0xd6830;
	constexpr uintptr_t kFnStreamSetVolume = 0xb3120;

	constexpr uintptr_t kFnMenuBgmChoose = 0x2d5040;
	constexpr uintptr_t kFnBgmSeek = 0xb2430;
	constexpr uintptr_t kFnStopSoundHolder = 0x394630;
	constexpr uintptr_t kSoundHolderPlayer = 0x8;
	constexpr uintptr_t kSoundPlayerBuffer = 0x4;

	constexpr uintptr_t kFnSePlay = 0xd9d70;
	constexpr uintptr_t kSoundMuted = 0x5a4714;
	constexpr uintptr_t kSeVolume = 0x5a4718;
	constexpr uint32_t kSeVolumeFull = 10000;
	constexpr uintptr_t kFnBattlePlayerSeLoad = 0x1239f0;
	constexpr uintptr_t kFnExStringText = 0x42c950;
	constexpr uintptr_t kFnCharaSetMessage = 0x485c10;
	constexpr int kBattlePlayerSeSlots = 16;
	constexpr uintptr_t kMenuBgmRemembered = 0x5a7f78;

	constexpr uintptr_t kNetplayActive = 0x5a49a0;
	constexpr uintptr_t kNetplayFrame = 0x5a49a4;
	constexpr uintptr_t kNetplayFrameB = 0x5a49a8;
	constexpr uintptr_t kRollbackCount = 0x845194;

	constexpr uintptr_t kGgpoSession = 0x4448858;
	constexpr uintptr_t kGgpoBackendVTable = 0x537910;
	constexpr uintptr_t kGgpoSpectatorBackendVTable = 0x5379f4;
	constexpr uintptr_t kGgpoPlayerEndpoints = 0xbd8;
	constexpr uintptr_t kGgpoSpectatorHostEndpoint = 0x450;
	constexpr uintptr_t kGgpoPlayerCount = 0x5d868;
	constexpr int kGgpoMostPlayers = 4;
	constexpr uintptr_t kGgpoEndpointUdp = 0x04;
	constexpr uintptr_t kGgpoEndpointQueue = 0x24;
	constexpr uintptr_t kGgpoEndpointRoundTrip = 0x860;
	constexpr uintptr_t kGgpoEndpointKbpsSent = 0x86c;
	constexpr uintptr_t kGgpoEndpointLocalBehind = 0x898;
	constexpr uintptr_t kGgpoEndpointRemoteBehind = 0x89c;
	constexpr uintptr_t kFnGgpoUdpLog = 0xa0e20;
	constexpr uintptr_t kFnGgpoReceive = 0xa0e90;
	constexpr size_t kGgpoPacketTypeAt = 0x04;
	constexpr uint8_t kGgpoInputPacket = 3;
	constexpr size_t kGgpoInputStartFrameAt = 0x25;
	constexpr size_t kGgpoInputBitCountAt = 0x31;
	constexpr size_t kGgpoInputSizeAt = 0x33;
	constexpr size_t kGgpoMostInputBytes = 32;
	constexpr size_t kGgpoInputBitsAt = 0x34;
	constexpr uintptr_t kFnRoomBlobHexDecode = 0xe5780;
	constexpr size_t kRoomBlobBufferBytes = 0x400;
	constexpr uintptr_t kFnGgpoProtocolLog = 0xa2280;
	constexpr uintptr_t kFnGgpoPeer2PeerCtor = 0x9d110;
	constexpr uintptr_t kFnGameOperatorDeleteSized = 0x99082;
	constexpr uintptr_t kFnSerializeBattleState = 0x1bff80;
	constexpr uintptr_t kFnSerializeChara = 0x145ed0;
	constexpr uintptr_t kFnSerializeBattleObject = 0x147a10;
	constexpr uintptr_t kFnSerializeActiveObjectTable = 0x12d6c0;
	constexpr uintptr_t kFnSerializeEffectList = 0x1b50c0;
	constexpr uintptr_t kFnSerializeHitRecord = 0x14db70;
	constexpr uintptr_t kFnSerializeTrackedSlotData = 0x16bf20;
	constexpr uintptr_t kFnDeserializeHudOverlay = 0x12a430;
	constexpr uintptr_t kFnDeserializePaniManager = 0x206410;
	constexpr uintptr_t kFnDeserializePaniAnime = 0x2068d0;
	constexpr uintptr_t kHudOverlaySlots = 0x5a4fac;
	constexpr int kHudOverlaySlotCount = 3;
	constexpr uintptr_t kPlayerDataSubObjAsset = 0x54;
	constexpr uintptr_t kPlayerDataSubObjFlag = 0x58;
	constexpr uintptr_t kPlayerDataSubObjPrev = 0x5c;
	constexpr uintptr_t kCommonBattleObject = 0xc60110;
	constexpr uintptr_t kTrainingSaveStateActiveFlag = 0x657972;
	constexpr uintptr_t kTrainingSaveStateValid = 0x657fc8;
	constexpr uintptr_t kTrainingSaveStatePending = 0x657fcc;
	constexpr uintptr_t kTrainingSaveStateBuffer = 0x657fd0;
	constexpr size_t kTrainingSaveStateBufferBytes = 0x100000;
	constexpr uintptr_t kTrainingSaveStateCommand = 0x874cdc;
	constexpr uintptr_t kCharaEffectAssetsBase = 0x758;
	constexpr uintptr_t kFnGgpoSpectatorFactory = 0x9e840;
	constexpr uintptr_t kFnGgpoFreeBuffer = 0x1c1040;
	constexpr uintptr_t kFnGgpoSaveState = 0x1c1070;
	constexpr uintptr_t kGgpoFreeBufferFreeCall = 0x06;
	constexpr uintptr_t kGgpoSaveStateMallocCall = 0x1a;
	constexpr size_t kGgpoSaveStateBytes = 0x100000;
	constexpr uintptr_t kGgpoSavedFrames = 0x4448854;
	constexpr uintptr_t kTimeSyncPendingStalls = 0x38c5a9c;
	constexpr uintptr_t kTimeSyncLevel = 0x3802a5c;
	constexpr uintptr_t kSiteTimeSyncSpread = 0x9ce89;
	constexpr uintptr_t kSiteTimeSyncNextCheck = 0x9ceb0;
	constexpr uintptr_t kSiteTimeSyncRearmSpread = 0xa62b3;
	constexpr uintptr_t kSiteTimeSyncTail = 0x4dde23;
	constexpr uintptr_t kSiteAdvantageRoundTrip = 0x9c888;
	constexpr uintptr_t kSiteTimeSyncAverages = 0x9cd23;
	constexpr uintptr_t kTimeSyncAverageDivisor = 0x56a270;

	constexpr uintptr_t kFnBulkSendChunk = 0x2000a0;
	constexpr uintptr_t kFnBulkRecvAck = 0x200260;
	constexpr uintptr_t kFnSendP2PPacketCh0 = 0x10cd20;
	constexpr uintptr_t kFnMatchmakingFrameTick = 0x1dce20;

	constexpr uintptr_t kSiteGgpoSyncRetry = 0x0a28a5;
	constexpr uintptr_t kSiteRankCase7Timeout = 0x1dc675;
	constexpr uintptr_t kSiteRankCase9Timeout = 0x1dc280;
	constexpr uintptr_t kSiteLobbyBulkTimeout = 0x1de780;
	constexpr uintptr_t kSiteRankBattleNoSync = 0x1289e3;
	constexpr uintptr_t kSiteSigPingTimeoutA = 0x1fbce6;
	constexpr uintptr_t kSiteSigPingTimeoutB = 0x1fc4c7;
	constexpr uintptr_t kSiteSigPingSlotTimeoutA = 0x1fb9e4;
	constexpr uintptr_t kSiteSigPingSlotTimeoutB = 0x1fc644;

	constexpr uintptr_t kBulkSendState = 0xcbb2d0;
	constexpr uintptr_t kBulkRecvState = 0xcbb2d4;
	constexpr uintptr_t kBulkTargetPeerId = 0xcbb388;
	constexpr uintptr_t kBulkProbeTimer = 0xcbb3c4;
	constexpr uintptr_t kBulkProbeInterval = 0xcbb3c6;
	constexpr uintptr_t kBulkSendSeq = 0xcbb3c8;
	constexpr uintptr_t kBulkChunkSize = 0xcbb3ca;
	constexpr uintptr_t kBulkSendOffset = 0xcbb3cc;
	constexpr uintptr_t kBulkSendBuf = 0xcbb3d0;
	constexpr uintptr_t kBulkSendTotal = 0xcbb3d4;
	constexpr uintptr_t kBulkRecvSeq = 0xcbb3d8;
	constexpr uintptr_t kBulkRecvOffset = 0xcbb3dc;
	constexpr uintptr_t kBulkRecvTotal = 0xcbb3e0;
	constexpr uintptr_t kBulkRecvBuf = 0xcbb3e4;
	constexpr uintptr_t kBulkRecvCap = 0xcbb3e8;
	constexpr uintptr_t kBulkMutex = 0xcbb3ec;
	constexpr uintptr_t kBulkSendBuffer = 0x7582e8;
	constexpr uintptr_t kBulkRecvBuffer = 0x7672e8;

	constexpr uintptr_t kProfilePart1Len = 0x1d59330;
	constexpr uintptr_t kProfilePart2Len = 0x1d59334;
	constexpr uintptr_t kProfilePackedFlag = 0x1d59338;
	constexpr uintptr_t kMatchmakingMutex = 0x1d58fdc;
	constexpr uintptr_t kTrainingStandbyFlag = 0x1d58fe2;

	constexpr uintptr_t kFnAbortTrainingStandby = 0x1ff010;
	constexpr uintptr_t kFnRestartTrainingStandby = 0x1ff060;
	constexpr uintptr_t kFnPollTrainingStandbyStop = 0x1fed00;

	constexpr uintptr_t kTrainingStandbyState = 0x5a6310;
	constexpr uintptr_t kTrainingStandbyPromptState = 0x5a6314;
	constexpr uintptr_t kTrainingStandbyExitReason = 0x7582dc;
	constexpr uintptr_t kNetworkDisconnectFlagA = 0x44486da;
	constexpr uintptr_t kNetworkDisconnectFlagB = 0x657815;
	constexpr uintptr_t kNetworkDisconnectFlagC = 0x657816;
	constexpr uintptr_t kRankedStandbyOuterState = 0x2f45a08;
	constexpr uintptr_t kRankedStandbyErrorCategory = 0x2f45a34;
	constexpr uintptr_t kRankedStandbyStopFlag = 0x2f45a38;
	constexpr uintptr_t kRankedStandbyErrorCode = 0x2f6f3e4;
	constexpr uintptr_t kMatchmakingState = 0x1d58fc0;
	constexpr uintptr_t kMatchmakingAbortReason = 0x1d58fc8;
	constexpr uintptr_t kMatchmakingErrorCode = 0x1d58fcc;
	constexpr uintptr_t kLobbyCreateErrorStep = 0x1eafedc;
	constexpr uintptr_t kLobbyCreateErrorCode = 0x1eafee0;
	constexpr uintptr_t kRoomManagerError = 0x849544;
	constexpr uintptr_t kLobbySearchResult = 0x849524;
	constexpr uintptr_t kLobbySearchError = 0x5a5694;
	constexpr uintptr_t kFnRoomSearchRun = 0x0f7680;

	constexpr uintptr_t kFnLobbySlotDraw = 0x33db40;
	constexpr uintptr_t kLobbySlotSlideX = 0x274a0;
	constexpr uintptr_t kLobbySlotTable = 0x37d2400;
	constexpr size_t kLobbySlotStride = 0x78;
	constexpr uintptr_t kLobbySlotStateOffset = 0x04;
	constexpr uintptr_t kLobbySlotSteamIdOffset = 0x10;
	constexpr int kLobbySlotCount = 9;
	constexpr uintptr_t kGgpoSyncPlayers = 0x59c;
	constexpr uintptr_t kGgpoSyncInputSize = 0x5a0;
	constexpr uintptr_t kGgpoLastConfirmedFrame = 0x5a8;
	constexpr uintptr_t kGgpoInputQueues = 0x5b4;
	constexpr size_t kGgpoInputQueueStride = 0x1654;
	constexpr uintptr_t kGgpoQueueInputs = 0x28;
	constexpr size_t kGgpoQueueInputStride = 0x2c;
	constexpr int kGgpoQueueSlots = 128;
	constexpr uintptr_t kGgpoInputBits = 0x08;
	constexpr uintptr_t kGgpoLocalConnectStatus = 0xbc4;
	constexpr uintptr_t kSpectatorOnEvent = 0x28;
	constexpr int kGgpoEventSynchronized = 0x3ea;
	constexpr int kGgpoEventRunning = 0x3eb;
	constexpr int kGgpoEventDisconnected = 0x3ec;

	constexpr uintptr_t kReplaySaveMenu = 0x8435f0;
	constexpr uintptr_t kReplaySaveMenuState = 0x30;
	constexpr uintptr_t kReplaySaveMenuData = 0x48;
	constexpr uintptr_t kReplaySaveMenuDataCapacity = 0x4c;
	constexpr uintptr_t kReplaySaveMenuDataSize = 0x50;
	constexpr uintptr_t kReplaySaveMenuReplayId = 0x54;
	constexpr int kReplaySaveMenuWaitScores = 7;
	constexpr int kReplaySaveMenuWaitMoreScores = 9;
	constexpr int kReplaySaveMenuArmChain = 10;
	constexpr uintptr_t kScoreUploadStatus = 0x1d596a4;
	constexpr uintptr_t kScoreUploadStatusMore = 0x1d596cc;
	constexpr int kScoreUploadSlots = 3;
	constexpr int kScoreUploadPending = 1;
	constexpr int kScoreUploadDone = 2;
	constexpr uintptr_t kWebRequestSlots = 0x850220;
	constexpr uintptr_t kWebRequestLaunches = 0x1d59820;
	constexpr uintptr_t kTitleCloudSlots = 0x85026c;
	constexpr uintptr_t kTitleCloudLaunches = 0x1d59ce0;
	constexpr size_t kWebRequestSlotStride = 8;
	constexpr uintptr_t kWebRequestSlotPointer = 0x04;
	constexpr uintptr_t kWebRequestLaunchResult = 0x04;
	constexpr uintptr_t kWebRequestResult = 0x0c;
	constexpr uintptr_t kWebRequestFinished = 0x10;
	constexpr uintptr_t kRecordScoreVTable = 0x5511d0;
	constexpr uintptr_t kTitleCloudUploadVTable = 0x55144c;
	constexpr uintptr_t kReplayUploadChain = 0x1d5966c;
	constexpr int kReplayUploadChainIdle = 0;
	constexpr int kReplayUploadChainDone = 6;
	constexpr int kReplaySlotUploadKind = 4;
	constexpr uintptr_t kProfileReplayPublished = 0xc7442c;
	constexpr uintptr_t kProfileReplayId = 0xc74430;
	constexpr uintptr_t kFnStartReplaySlotUpload = 0x1fdb20;
	constexpr uintptr_t kFnStartProfileUpload = 0x1fd8f0;
	constexpr uintptr_t kSiteReplayMenuScoresStarted = 0x451fe8;
	constexpr uintptr_t kSiteReplayMenuScoreStatus = 0x4520fa;
	constexpr uintptr_t kSiteReplayMenuMoreStatus = 0x4523f9;
	constexpr uintptr_t kSiteReplayMenuArmChain = 0x4525e7;
	constexpr uintptr_t kSiteReplayMenuChainDone = 0x452735;
	constexpr uintptr_t kSiteChainPublishFlag = 0x1da6a9;
	constexpr uintptr_t kSiteChainPublishId = 0x1da6b0;
	constexpr uintptr_t kSiteTitleCloudLaunched = 0x1fe513;
	constexpr uintptr_t kSiteScoreUploadSlotRead = 0x1f3ca1;
	constexpr uintptr_t kSiteScoreUploadLaunched = 0x1f3ce8;

	constexpr uintptr_t kFnStartSessionFromDescription = 0x1c21c0;
	constexpr uintptr_t kFnStartSpectatorSession = 0x1c1d50;
	constexpr uintptr_t kFnChooseRoomSession = 0x2b0a00;
	constexpr uintptr_t kFnAddSpectatorEndpoint = 0x9cef0;
	constexpr uintptr_t kFnRankMatchSetup = 0x2e0840;
	constexpr uintptr_t kFnMatchDispatch = 0x2e1250;
	constexpr int kMatchCaseRank = 4;
	constexpr int kMatchCasePlayer = 7;
	constexpr int kMatchCaseMainMenu = 0xb;
	constexpr uintptr_t kFnSessionTeardown = 0x1c0550;
	constexpr uintptr_t kOnlineMatchFlag = 0x1d595ed;
	constexpr uintptr_t kStageSyncOption = 0x5a8572;
	constexpr uint8_t kStageSyncSeparate = 1;
	constexpr uintptr_t kNetworkStagePick = 0xc7e694;
	constexpr uintptr_t kNetworkProfile = 0xc7e670;
	constexpr uintptr_t kNetworkProfileChara = 0x4;
	constexpr uintptr_t kNetworkProfileColour = 0x8;
	constexpr uintptr_t kStageLocalPick = 0x4448868;
	constexpr uintptr_t kAfterMatchState = 0x84380c;
	constexpr int kAfterMatchAwaitRematch = 0x401;
	constexpr uintptr_t kAfterMatchMenu = 0x843808;
	constexpr uintptr_t kFnAfterMatchMenuItems = 0x451520;
	constexpr uintptr_t kFnAfterMatchMenuSide = 0x4507e0;
	constexpr uintptr_t kFnMenuDialogInput = 0x479180;
	constexpr uintptr_t kFnMenuDialogItemInit = 0x47bd20;
	constexpr uintptr_t kFnMenuDialogItemLabel = 0x47bc40;
	constexpr uintptr_t kFnMenuDialogItemHelp = 0x47bbd0;
	constexpr uintptr_t kFnMenuDialogItemAdd = 0x47b8c0;
	constexpr uintptr_t kFnMenuDialogItemFree = 0x47bcc0;
	constexpr uintptr_t kFnMenuDialogWord = 0x23bc0;
	constexpr int kBattleStartVsScreen = 2;
	constexpr uintptr_t kReplayRecording = 0x1d8a044;
	constexpr uintptr_t kReplaySaveResult = 0x1e8a15c;
	constexpr uintptr_t kFnApplyMatchBlock = 0x447f60;

	constexpr uintptr_t kGgpoSynchronizing = 0x5d864;
	constexpr uintptr_t kGgpoSpectatorCount = 0x5d85c;
	constexpr uintptr_t kGgpoSpectatorEndpoints = 0xbdc;
	constexpr size_t kGgpoEndpointStride = 0x2e64;
	constexpr int kGgpoMostSpectators = 32;
	constexpr uintptr_t kGgpoEndpointSteamLow = 0x18;
	constexpr uintptr_t kGgpoEndpointSteamHigh = 0x1c;
	constexpr uintptr_t kGgpoEndpointState = 0x888;
	constexpr uintptr_t kGgpoEndpointSyncTimeout = 0x1f3c;
	constexpr uintptr_t kGgpoEndpointShutdownAt = 0x1f40;
	constexpr uint32_t kGgpoStateDisconnected = 3;
	constexpr uint32_t kGgpoStateRunning = 2;
	constexpr uintptr_t kGgpoEndpointPendingOutput = 0x1ea8;
	constexpr uint32_t kGgpoLocalPort = 0xe4a;
	constexpr uintptr_t kFnSendPendingOutput = 0xa2940;

	constexpr uintptr_t kFnSpectatorPoll = 0x9d890;
	constexpr uintptr_t kFnSpectatorSyncInput = 0x9d800;
	constexpr int kGgpoVTablePoll = 1;
	constexpr int kGgpoNotReady = 4;
	constexpr uintptr_t kSpectatorSynchronizing = 0x32b4;
	constexpr uintptr_t kSpectatorNextFrame = 0x32c0;
	constexpr uintptr_t kSpectatorInputs = 0x32c4;
	constexpr size_t kSpectatorInputBytes = 0x2c;
	constexpr int kSpectatorInputSlots = 4096;

	constexpr size_t kSessionDescriptionSize = 0x280;
	constexpr size_t kSessionHolderSize = 0x908;
	constexpr uintptr_t kDescriptionGgpo = 0x00;
	constexpr uintptr_t kDescriptionLocalIndex = 0x08;
	constexpr uintptr_t kDescriptionLocalPort = 0x0c;
	constexpr uintptr_t kDescriptionFrameDelay = 0x10;
	constexpr uintptr_t kDescriptionPadSlot = 0x14;
	constexpr uintptr_t kDescriptionRemoteIp = 0x18;
	constexpr size_t kDescriptionRemoteIpBytes = 0x40;
	constexpr uintptr_t kDescriptionRemotePort = 0x58;
	constexpr uintptr_t kDescriptionRemoteSteamLow = 0x5c;
	constexpr uintptr_t kDescriptionRemoteSteamHigh = 0x60;
	constexpr int kDescriptionSpectatorIndex = 2;
	constexpr uintptr_t kInputDelayOption = 0x5a862a;
	constexpr uintptr_t kNetplayPadSlot = 0x7762e8;

	constexpr uintptr_t kMatchRecords = 0x1d59b50;
	constexpr size_t kMatchRecordsSize = 0x80;
	constexpr uintptr_t kMatchRecordStride = 0x40;
	constexpr uintptr_t kMatchRecordStage = 0x24;
	constexpr int kMatchRecordLocal = 0;
	constexpr int kMatchRecordRemote = 1;
	constexpr uintptr_t kMatchKind = 0x1d58fe4;
	constexpr int kMatchKindRank = 1;
	constexpr int kMatchKindPlayer = 2;
	constexpr uintptr_t kMatchLocalSide = 0x1d59520;
	constexpr uintptr_t kMatchRemoteSide = 0x1d59524;
	constexpr int kMatchSpectatorSide = -1;
	constexpr uintptr_t kMatchSettingsWin = 0x1d58fd4;
	constexpr uintptr_t kMatchSeedCounter = 0x1d595e0;
	constexpr uintptr_t kRollbackSpareWord = 0x1d595e8;
	constexpr uintptr_t kRoomSettings = 0x1d59860;
	constexpr size_t kRoomSettingsSize = 0x248;
	constexpr uintptr_t kReadyFlags = 0x1d5962c;
	constexpr int kReadyPhasesPerSide = 3;
	constexpr int kReadyBattleStart = 1;
	constexpr int kReadyAfterMatch = 2;
	constexpr uintptr_t kBattleStartState = 0x843578;
	constexpr uintptr_t kBattleSessionState = 0x43fa8a0;
	constexpr uintptr_t kBattleCharaRecord = 0x776c78;
	constexpr size_t kBattleCharaRecordStride = 0x40;
	constexpr uintptr_t kBattleCharaColor = 0x758184;
	constexpr uintptr_t kBattleCharaExtra = 0x75818c;
	constexpr size_t kBattleCharaSlotStride = 0x1c;
	constexpr uintptr_t kBattleBgm = 0x4448fe4;
	constexpr uintptr_t kBattleRuleA = 0x4448798;
	constexpr uintptr_t kBattleRuleB = 0x444879c;
	constexpr uintptr_t kBattleRuleC = 0x4448768;
	constexpr uintptr_t kBattleRuleD = 0x444876c;

	constexpr uintptr_t kFnOnLobbyChatUpdate = 0x102100;
	constexpr uintptr_t kLobbyChatUpdateUser = 0x08;
	constexpr uintptr_t kLobbyChatUpdateFlags = 0x18;

	constexpr uintptr_t kSessionManager = 0x848f08;
	constexpr uintptr_t kSessionManagerLobbyId = 0x849031;
	constexpr uintptr_t kSessionManagerLobbyCount = 0x84903c;
	constexpr uintptr_t kPadStateTable = 0x1d59d88;
	constexpr size_t kPadStateStride = 0x9c;
	constexpr uintptr_t kRoomPolicyStringTable = 0x5dee64;
	constexpr uintptr_t kFnOnGameLobbyJoinRequested = 0xe5a70;
	constexpr uintptr_t kNetworkInitError = 0x5a6278;
	constexpr uintptr_t kNetworkStepState = 0x1eafed8;
	constexpr uintptr_t kNetworkStepErrorKind = 0x1eafedc;
	constexpr int kNetworkStepError = 10;
	constexpr uintptr_t kNetworkFlowError = 0x1eaff38;

	constexpr uintptr_t kMenuPad = 0x5a4358;
	constexpr uintptr_t kNetworkPad = 0x7762e8;
	constexpr int kNoPad = -1;
	constexpr int kNetworkStartupPad = 0;

	constexpr uintptr_t kSaveDataPadConfig = 0x5a8630;
	constexpr uintptr_t kPadConfigSysBase = 0x4438960;
	constexpr uintptr_t kPadConfigSysStride = 0x84;
	constexpr uintptr_t kPadConfigSysButtons = 0x04;
	constexpr int kPadConfigButtonCount = 12;
	constexpr int kPadConfigSlotCount = 4;

	constexpr uintptr_t kFnOpenNetworkMenu = 0x2dae70;
	constexpr uintptr_t kNetworkMenu = 0x1eb85c0;
	constexpr uintptr_t kNetworkMenuState = 0x00;
	constexpr uintptr_t kNetworkMenuPending = 0x08;
	constexpr uintptr_t kNetworkMenuList = 0x10;
	constexpr uintptr_t kNetworkMenuPick = 0x14;
	constexpr uintptr_t kNetworkMenuProfileCard = 0x4c;
	constexpr uintptr_t kProfileCardState = 0x00;
	constexpr uintptr_t kProfileCardDismiss = 0x08;
	constexpr uint32_t kProfileCardDone = 4;
	constexpr int kNetworkPickCreateRoom = 5;

	constexpr uintptr_t kFnPlayerMatchResult = 0x3bf900;
	constexpr uintptr_t kFnPlayerMatchExitToMenu = 0x3bdce0;
	constexpr uintptr_t kFnPlayerMatchStartBattle = 0x2df3b0;
	constexpr uintptr_t kFnAdvanceNetplayFrame = 0x1c09a0;
	constexpr uintptr_t kFnTrainingResetCheck = 0x15b8b0;
	constexpr uintptr_t kFnBattlePauseUpdate = 0x15d350;
	constexpr uintptr_t kFnInitRound = 0x1cf050;
	constexpr uintptr_t kFnStepBattleStartFrame = 0x243b00;
	constexpr uintptr_t kFnSeedBattleRng = 0x0198c0;
	constexpr uintptr_t kFnChangeRoomAddRow = 0x378e10;
	constexpr uintptr_t kFnCreateRoomAddRow = 0x37ac90;
	constexpr uintptr_t kFnChangeRoomApply = 0x359df0;
	constexpr uintptr_t kFnCreateRoomApply = 0x35ff30;
	constexpr uintptr_t kFnChangeRoomCommit = 0x2e2b60;
	constexpr uintptr_t kFnCreateRoomCommit = 0x3bebf0;
	constexpr uintptr_t kFnRoomSearchRowDraw = 0x369070;
	constexpr uintptr_t kFnRoomPolicyDraw = 0x32a040;
	constexpr uintptr_t kFnTrainingMenuTick = 0x1acac0;
	constexpr uintptr_t kFnRoomExtraMenuUpdate = 0x2d0c90;
	constexpr uintptr_t kFnPollMatchPeerLoss = 0x1c0410;
	constexpr uintptr_t kFnAnnounceReturnToRoom = 0x2c2560;
	constexpr uintptr_t kRoomLeaveReason = 0x7582dc;
	constexpr int kRoomLeaveReasonReturn = 0x0f;
	constexpr uintptr_t kRoomLeaveSide = 0x7582d9;
	constexpr uintptr_t kRoomMemberReturning = 0xcbd15f;
	constexpr uintptr_t kRoomFlags = 0xcbde30;
	constexpr uint32_t kRoomFlagOwnerGone = 0x20;
	constexpr uintptr_t kBattleExitOptions = 0x150e2bc;
	constexpr size_t kBattleExitOptionsBytes = 8;
	constexpr uintptr_t kBattleExitRequest = 0x150e2c4;
	constexpr uint32_t kBattleExitToRoom = 0x10000;
	constexpr uintptr_t kFnClearBattleSounds = 0x0d9910;
	constexpr uintptr_t kFnApplyQuickSelect = 0x1a87e0;
	constexpr uintptr_t kFnApplyTrainingSettings = 0x1ac3b0;
	constexpr uintptr_t kFnDeserializeBattleState = 0x1bfa30;
	constexpr uintptr_t kSoundManager = 0x5a46f0;
	constexpr uintptr_t kBattleStartSkipVs = 0x84357c;
	constexpr uintptr_t kBattleStartReloadFlag = 0x843590;
	constexpr uintptr_t kQuickSelectP1Chara = 0x87acc4;
	constexpr uintptr_t kQuickSelectP2Chara = 0x87acc8;
	constexpr uintptr_t kQuickSelectStage = 0x87accc;
	constexpr uintptr_t kQuickSelectBgm = 0x87acd0;
	constexpr uintptr_t kPlayerColorP1 = 0x875104;
	constexpr uintptr_t kPlayerColorP2 = 0x877b8c;
	constexpr uintptr_t kNetplayInputExtraByte = 0x1d59561;
	constexpr uintptr_t kTrainingPadPromptFlag = 0x657fc4;
	constexpr uintptr_t kRoomSearchManagerPtr = 0x849520;
	constexpr uintptr_t kRoomDirectionSetting = 0x1d598a0;
	constexpr uintptr_t kPauseMenuTrigger = 0x657ea0;
	constexpr uintptr_t kTrainingResetPosCode = 0x5a5880;
	constexpr uintptr_t kBattlePauseActive = 0x874894;
	constexpr uintptr_t kBattlePauseFlag = 0x874898;
	constexpr uintptr_t kBattlePauseResumeFlag = 0x87489c;
	constexpr uintptr_t kTrainingMenuOpenerSide = 0x8748a4;
	constexpr uintptr_t kTrainingMenuOpenFlag = 0x8748a8;
	constexpr uintptr_t kBattlePauseUiFlag = 0x654c9c;
	constexpr uintptr_t kRollbackResimFlag = 0x87d424;
	constexpr int kResimulatingFrame = 2;
	constexpr uintptr_t kRoomExtraMenuOpenCmd = 0xcc795c;
	constexpr uintptr_t kStartButtonSwapped = 0x150e2c8;
	constexpr uintptr_t kPadConfigFn1Button = 0x28;
	constexpr uintptr_t kPadConfigFn2Button = 0x2c;
	constexpr uintptr_t kKeyTriggerFn1Offset = 0x75;
	constexpr uintptr_t kKeyTriggerFn2Offset = 0x7e;
	constexpr uintptr_t kKeyTriggerLagCursor = 0x5f8fe0;
	constexpr uintptr_t kRoomSearchSlideX = 0x210;
	constexpr uintptr_t kPlayerMatchRoot = 0x2f6f54c;
	constexpr uintptr_t kPlayerMatchState = 0x00;
	constexpr uintptr_t kPlayerMatchMode = 0x0c;
	constexpr uintptr_t kPlayerMatchDialogStep = 0x2c;
	constexpr uintptr_t kPlayerMatchCreateMenu = 0x3c;
	constexpr uintptr_t kPlayerMatchCreateAnswer = 0x40;
	constexpr uintptr_t kPlayerMatchRoomType = 0x708;
	constexpr uintptr_t kPlayerMatchSettings = 0x728;
	constexpr uintptr_t kPlayerMatchAltSettings = 0x7d4;
	constexpr uintptr_t kPlayerMatchUseAltSettings = 0xd6c;
	constexpr uint32_t kPlayerMatchEntryState = 2;
	constexpr uint32_t kPlayerMatchCreateScreen = 4;
	constexpr uint32_t kPlayerMatchModeInvite = 2;
	constexpr uint32_t kPlayerMatchDialogOpen = 1;
	constexpr uint32_t kCreateMenuChoosing = 0;
	constexpr int kCreateMenuUnanswered = -1;
	constexpr int kCreateMenuCreateRoom = 0;

	constexpr uintptr_t kMenuPages = 0x04;
	constexpr size_t kMenuPageStride = 0x0c;
	constexpr size_t kMenuRowStride = 0xfc;
	constexpr uintptr_t kMenuRowValue = 0x4c;
	constexpr int kRoomCapacityRow = 3;
	constexpr int kRoomCapacityTwoPeople = 0;
	constexpr int kRoomRematchRow = 11;
	constexpr int kRoomRoundsRow = 12;
	constexpr int kRoomRoundTimeRow = 13;
	constexpr int kRoomType1RematchRow = 7;
	constexpr int kRoomType1RoundsRow = 8;
	constexpr int kRoomType1RoundTimeRow = 9;
	constexpr int kRoomAltRematchRow = 5;
	constexpr int kRoomAltRoundsRow = 6;
	constexpr int kRoomAltRoundTimeRow = 7;
	constexpr int kRoomRoundsTwo = 1;
	constexpr int kRoomRoundTimeDefault99 = 2;

	constexpr uintptr_t kRoomTaskState = 0xcbcf90;
	constexpr uintptr_t kRoomQuestion = 0xcbde38;
	constexpr int kRoomQuestionNone = 0;
	constexpr int kRoomQuestionLeave = 1;
	constexpr uintptr_t kRoomQuestionAnswer = 0xcbde3c;
	constexpr int kRoomQuestionUnanswered = -1;
	constexpr uintptr_t kRoomMemberChoice = 0xcbcfb8;
	constexpr uintptr_t kRoomMemberChoiceLast = 0xcbcfbc;
	constexpr int kRoomChoiceRematch = 2;
	constexpr uintptr_t kRoomFightersKept = 0xcbcfc0;
	constexpr uintptr_t kFnRoomBattleCommand = 0x2d6450;
	constexpr uintptr_t kFnRoomIdleStep = 0x2ca200;
	constexpr uintptr_t kFnRoomSetReady = 0x2cf130;
	constexpr uintptr_t kRoomMemberInSelect = 0xcbd15c;
	constexpr uintptr_t kRoomMemberBackFromSelect = 0xcbd15e;
	constexpr uintptr_t kRoomSelectResult = 0x1d54b10;
	constexpr int kRoomSelectNewProfile = 1;
	constexpr uintptr_t kRoomInSelect = 0x1d54b16;
	constexpr uintptr_t kRoomLeaveSeatStep = 0x1d54b20;
	constexpr int kRoomLeaveSeatFirstStep = 1;
	constexpr uintptr_t kRoomLeaveSeatKind = 0x1d54b24;
	constexpr int kRoomLeaveSeatToSelect = 1;
	constexpr uintptr_t kRoomLeaveSeatIcon = 0x1d54b28;
	constexpr int kRoomLoadingIcon = 900;
	constexpr uintptr_t kRoomLeaveSeatActive = 0x1d54b2c;
	constexpr uintptr_t kBattleCommandSkipVs = 0x1eb85a4;
	constexpr uintptr_t kBattleCommandKeepFighters = 0x1eb85a8;
	constexpr uintptr_t kRoomLocalMember = 0xcbcfd4;
	constexpr uintptr_t kRoomOwner = 0xcbde34;
	constexpr uint16_t kRoomNoOwner = 0xffff;
	constexpr uintptr_t kRoomMemberSlots = 0xcbcfd8;
	constexpr uintptr_t kRoomMemberSteamIds = 0xcbcfe8;
	constexpr size_t kRoomMemberNetStride = 0x198;
	constexpr uintptr_t kRoomOrderCount = 0x1eaffb8;
	constexpr uintptr_t kRoomOrder = 0x1eaffbc;
	constexpr uintptr_t kRoomOrderSecond = 0x1eaffbe;
	constexpr uintptr_t kRoomSeatReady = 0x1eaff68;
	constexpr int kRoomSeats = 2;
	constexpr uintptr_t kFnRoomRequestStateBroadcast = 0x2bffb0;
	constexpr int kRoomMembers = 9;
	constexpr uintptr_t kRoomMemberStride = 0xb8;
	constexpr uintptr_t kRoomMemberRematchWins = 0xcbdeb0;
	constexpr uintptr_t kRoomMemberRematchLosses = 0xcbdeb4;
	constexpr uintptr_t kRoomRematchLimit = 0x1d59894;
	constexpr uintptr_t kRematchMostWins = 0x1eb0028;
	constexpr uintptr_t kFnRematchTally = 0x2c3200;
	constexpr uintptr_t kBattleStartSessionStep = 0x43fce10;
	constexpr uintptr_t kBattleStartHandshake = 0x3805598;
	constexpr uintptr_t kNetworkSubScene = 0x1eb0060;
	constexpr uintptr_t kNetworkSubTask = 0x1eb006c;
	constexpr uintptr_t kNetworkRoomScreenLight = 0x1eb007c;
	constexpr uintptr_t kNetworkHeaderLoaded = 0x83af88;
	constexpr uintptr_t kNetworkExitStage = 0x1d5a53c;
	constexpr uintptr_t kNetworkExitResult = 0x1d5a540;
	constexpr uintptr_t kNetworkExitPending = 0x1d5a544;
	constexpr uintptr_t kNetworkCommand = 0x1eb859c;
	constexpr int kNetworkExitResultRoom = 1;
	constexpr int kNetworkExitStageDispatch = 3;
	constexpr int kNetworkCommandRoomBattle = 4;
	constexpr int kRoomTaskPostMatchBarrier1 = 0x0f;
	constexpr int kRoomTaskPostMatchBarrier2 = 0x10;
	constexpr int kRoomTaskPostMatchCleanup = 0x11;
	constexpr int kRoomTaskPostMatchBarrier3 = 0x12;
	constexpr int kRoomTaskIdle = 0x13;
	constexpr int kRoomTaskWaitingForMatch = 0x14;
	constexpr int kRoomTaskBattleStarting = 0x16;
	constexpr int kRoomTaskBarrier = 0x17;
	constexpr int kRoomTaskBattle = 0x18;
	constexpr int kRoomTaskReloadScreen = 0x1a;
	constexpr uintptr_t kFnRoomPostBattleReset = 0x1deb30;
	constexpr uintptr_t kFnRoomEnterIdle = 0x2cc400;
	constexpr uintptr_t kFnRoomHeaderOpenPlain = 0x317e80;
	constexpr uintptr_t kFnRoomHeaderOpenSearch = 0x317ee0;
	constexpr uintptr_t kFnRoomHeaderOpenCreate = 0x317f90;
	constexpr uintptr_t kFnRoomSpectatorPrepare = 0x2cc070;
	constexpr uintptr_t kFnRoomRulesToBattle = 0x2ca030;
	constexpr uintptr_t kFnRoomMatchStarting = 0x2cbfa0;
	constexpr uintptr_t kNetplayPadSlotA = 0x5f23c4;
	constexpr uintptr_t kNetplayPadSlotB = 0x5f23c8;
	constexpr uintptr_t kNetplayPadOwnerA = 0x5f23cc;
	constexpr uintptr_t kNetplayPadOwnerB = 0x5f23d0;
	constexpr uintptr_t kExternalInputExtra = 0x1d595f0;
	constexpr uintptr_t kGgpoSpectatorCursor = 0x5d870;
	constexpr uintptr_t kGgpoDisconnectTimeout = 0x5d87c;
	constexpr uintptr_t kRoomExtraMenu = 0xcc7960;
	constexpr uintptr_t kRoomExtraMenuState = 0x1c;
	constexpr uintptr_t kRoomExtraMenuClosing = 0x20;
	constexpr uintptr_t kRoomExtraMenuHidden = 0x84695c;
	constexpr uintptr_t kRoomExtraMenuLabels = 0x83af10;
	constexpr uintptr_t kFnRoomExtraMenuDraw = 0x3c7d50;
	constexpr uintptr_t kFnRoomExtraMenuClose = 0x3c7af0;
	constexpr uintptr_t kFnRoomExtraMenuFirstItem = 0x3c9d20;
	constexpr uintptr_t kFnTextDraw = 0xcc3f0;
	constexpr uintptr_t kMatchSideFlag = 0x5a5940;
	constexpr uintptr_t kMatchViewSide = 0x5a3e2c;
	constexpr int kSceneRoomBattleStart = 15;
	constexpr uintptr_t kGgpoEndpointLastReceived = 0x1eac;

	constexpr uintptr_t kPlayerCardBlock = 0x5be238;
	constexpr size_t kPlayerCardBlockSize = 0x4000;

	constexpr uintptr_t kCardTitleText = 0x5be2a0;
	constexpr size_t kCardTitleTextBytes = 0x40;
	constexpr size_t kReplayTitleBytes = 0x20;

	constexpr uintptr_t kCardPlateFrame = 0x5be3b8;
	constexpr uintptr_t kCardPlatePanel = 0x5be3bc;
	constexpr uintptr_t kCardPlateChara = 0x5be3c0;
	constexpr uintptr_t kCardIp = 0x5be3c4;
	constexpr uintptr_t kCardTitleId = 0x5be3c8;
	constexpr uintptr_t kCardPlateBase = 0x5be3cc;

	constexpr uintptr_t kTitleWords = 0x5ac957;
	constexpr size_t kTitleWordStride = 0x21;
	constexpr int kTitleWordCount = 3;

	constexpr uintptr_t kOwnedFrameList = 0x5aaad7;
	constexpr uintptr_t kOwnedPanelList = 0x5aaed7;
	constexpr uintptr_t kOwnedCharaList = 0x5ab2d7;
	constexpr uintptr_t kOwnedBaseList = 0x5ab6d7;

	constexpr uintptr_t kOwnedFrameCount = 0x5ac9bd;
	constexpr uintptr_t kOwnedPanelCount = 0x5ac9c1;
	constexpr uintptr_t kOwnedCharaCount = 0x5ac9c5;
	constexpr uintptr_t kOwnedBaseCount = 0x5ac9c9;

	constexpr int kOwnedMax = 256;

	constexpr uintptr_t kColourEquipped = 0x5c006c;
	constexpr uintptr_t kColourUnlockBits = 0x5c0418;
	constexpr uintptr_t kColourSlots = 0x5c0a38;

	constexpr uintptr_t kColourSlotsLive = 0x4433ef0;
	constexpr uintptr_t kColourUnlockTable = 0x4447fb0;

	constexpr int kColourCharacterMax = 64;
	constexpr int kColourUnlockCharacterMax = 32;
	constexpr int kColourUnlockStride = 0x2f;

	constexpr int kColourSlotsPerCharacter = 8;
	constexpr int kColourEntriesPerSlot = 8;

	constexpr int kColourFreeBelow = 10;
	constexpr int kColourUnlockBitCount = 32;

	constexpr uintptr_t kFnColourPickerInput = 0x24e780;
	constexpr uintptr_t kFnColourPickerList = 0x24ed10;
	constexpr int kColourPickerListCapacity = 64;
	constexpr int kColourPickerConfirmed = 0xff;
	constexpr int kColourPickerCancelled = -1;

	constexpr uintptr_t kCharaSelectSides = 0x776c78;
	constexpr uintptr_t kCharaSelectSideStride = 0x40;
	constexpr uintptr_t kCharaSelectSideChara = 0x0;
	constexpr uintptr_t kCharaSelectSideColour = 0x4;
	constexpr uintptr_t kCharaSelectSideExtra = 0x8;
	constexpr uintptr_t kCharaSelectSideState = 0x18;
	constexpr uintptr_t kCharaSelectSideCellBefore = 0x4;
	constexpr uintptr_t kCharaSelectSideControllerBefore = 0xc;
	constexpr uintptr_t kCharaSelectSideRefreshBefore = 0x10;
	constexpr int kCharaSelectRandom = 99;
	constexpr uint32_t kCharaSelectSidePicking = 0;
	constexpr uintptr_t kFnCharaSelectInput = 0x24abf0;
	constexpr uintptr_t kFnCharaSelectTakesInput = 0x250560;
	constexpr uintptr_t kCharaSelectDialog = 0x776f6c;
	constexpr uint32_t kCharaSelectSideDone = 7;
	constexpr uint32_t kCharaSelectInputCancel = 0x40000000;
	constexpr uintptr_t kCharaSelectInputs = 0xcbba08;
	constexpr uintptr_t kCharaSelectInputStride = 0x14;
	constexpr uintptr_t kCharaSelectInputPressed = 0x8;
	constexpr uint32_t kCharaSelectInputConfirm = 0x1fffffff;

	constexpr uintptr_t kCharaSelectScreen = 0x776be4;
	constexpr uintptr_t kColourSelectStride = 0x38;
	constexpr uintptr_t kColourSelectAltMode = 0xd4;

	constexpr uintptr_t kFnColourWindowDraw = 0x2445f0;
	constexpr uintptr_t kColourWindowSide = 0x0;
	constexpr uintptr_t kColourWindowChara = 0x4;
	constexpr uintptr_t kColourWindowColour = 0x8;
	constexpr uintptr_t kColourWindowIndex = 0xe4;
	constexpr uintptr_t kColourWindowCount = 0xe8;

	constexpr uintptr_t kFnMenuText = 0x4a74b0;
	constexpr uintptr_t kFnMenuWordLookUp = 0x461cc0;
	constexpr uintptr_t kMenuCursorArt = 0x843c34;
	constexpr uintptr_t kMenuCursorArtFrames = 0x8;

	constexpr uintptr_t kFnBindQueuedTarget = 0x47f5c0;
	constexpr uintptr_t kQueuedTargetHolder = 0x8;

	constexpr uintptr_t kColourNameTable = 0x85d4e4;
	constexpr uintptr_t kColourNameTableIndex = 0x874704;
	constexpr uintptr_t kColourNameCharaStride = 0x8d0;
	constexpr uintptr_t kColourNameStride = 0x30;
	constexpr uintptr_t kColourNameSwatch = 0x4;
	constexpr uintptr_t kColourNameSwatchStride = 0x4;
	constexpr uintptr_t kColourNameText = 0x10;
	constexpr int kColourNameSwatches = 3;

	constexpr uintptr_t kPlayerDataSelectColour = 0x10;

	constexpr uintptr_t kFnObjectDraw = 0x1ce3c0;
	constexpr uintptr_t kCharaObjectFlags = 0x7c;
	constexpr uint32_t kCutInPortraitMask = 0x00c00000;
	constexpr int kObjectTypeVTableSlot = 3;
	constexpr int kObjectTypeCharacter = 1;
	constexpr int kObjectTypeEffect = 2;

	constexpr uintptr_t kFnBlackoutDraw = 0x12b3d0;
	constexpr uintptr_t kFnBlackoutAlpha = 0x12b360;
	constexpr uintptr_t kBlackoutActiveIndex = 0x5a4f94;
	constexpr uintptr_t kBlackoutEntriesBegin = 0x5a4f98;
	constexpr size_t kBlackoutEntryStride = 0x5c;
	constexpr uintptr_t kBlackoutEntryDone = 0x0c;
	constexpr uintptr_t kBlackoutEntryTeam = 0x14;
	constexpr int kBlackoutFadeSlotCount = 3;

	constexpr uintptr_t kFnMissionClearedRead = 0x433890;
	constexpr uintptr_t kFnMissionClearedWrite = 0x4338f0;
	constexpr uintptr_t kFnMissionClearedWriteSecond = 0x4339a0;
	constexpr uintptr_t kFnMissionTally = 0x432320;
	constexpr uintptr_t kFnMissionCategoryCount = 0x43dc30;
	constexpr uintptr_t kMissionManager = 0x43f4000;
	constexpr uintptr_t kMissionManagerInfo = 0x9c8;
	constexpr uintptr_t kMissionManagerFlagsBase = 0x1124;
	constexpr uintptr_t kMissionInfoList = 0x4;
	constexpr uintptr_t kMissionInfoFlags = 0xb8;
	constexpr uintptr_t kMissionListBegin = 0x1c;
	constexpr uintptr_t kMissionListEnd = 0x20;
	constexpr uintptr_t kMissionItemSaveSlot = 0xa4;
	constexpr uintptr_t kMissionFlagBlockBytes = 0x400;
	constexpr int kMissionFlagFirstCharacter = -4;
}
