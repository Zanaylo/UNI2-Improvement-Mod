#pragma once

#include "Game/Rulesets/Rules/CodeVariantRule.h"

namespace CodeRuleBytes
{
	constexpr CodeVariantRule::Variant<6> kFrameExit = {
		{ 0x80, 0x7d, 0xdf, 0x00, 0x75, 0x19 },
		{ 0x80, 0x7d, 0xdf, 0x00, 0x90, 0x90 },
	};

	// Damage scaled down to nothing is 1 in UNI2 and 10 in every older game, chip included.
	constexpr CodeVariantRule::Variant<5> kLeastDamage = {
		{ 0xb8, 0x01, 0x00, 0x00, 0x00 },
		{ 0xb8, 0x0a, 0x00, 0x00, 0x00 },
	};

	// UNI2 and [cl-r] move everyone and only then read the commands of both players.
	constexpr CodeVariantRule::Variant<2> kSecondCommandPass = {
		{ 0x74, 0x12 },
		{ 0x90, 0x90 },
	};

	// UNI2 gives the cycle to an empty GRD when the other one is broken. The older code stops at the tie.
	// The training's "Player side Vorpal" marks the other side in these same tests: skipping them all turned it into a tie.
	constexpr CodeVariantRule::Variant<8> kCycleTieFirst = {
		{ 0x85, 0xc9, 0x75, 0x2e, 0x85, 0xc0, 0x7f, 0x2a },
		{ 0x33, 0xc9, 0x33, 0xc0, 0x90, 0x90, 0x90, 0x90 },
	};
	constexpr CodeVariantRule::Variant<6> kCycleTieSecond = {
		{ 0x75, 0x22, 0x85, 0xf6, 0x7f, 0x1e },
		{ 0x90, 0x90, 0x85, 0xf6, 0x90, 0x90 },
	};

	// With two hits on one frame UNI2 wants a guard that stops both, and a command throw cancels the other's damage.
	constexpr CodeVariantRule::Variant<2> kSharedGuard = {
		{ 0x7e, 0x3c },
		{ 0xeb, 0x3c },
	};
	constexpr CodeVariantRule::Variant<2> kSharedDamage = {
		{ 0x74, 0x5c },
		{ 0xeb, 0x5c },
	};

	// Two players on the same X: [cl-r] and UNI2 use the order they had before, older games the side each one faces.
	constexpr CodeVariantRule::Variant<2> kSameSpotPush = {
		{ 0x75, 0x23 },
		{ 0xeb, 0x23 },
	};
	constexpr CodeVariantRule::Variant<2> kSameSpotFacing = {
		{ 0x8b, 0x0c },
		{ 0xeb, 0x21 },
	};

	// Backing off while the other player is in hitstun: UNI2 takes GRD only during the hitstop, [cl-r] and [st] all along.
	constexpr CodeVariantRule::Variant<2> kRetreatLoss = {
		{ 0x74, 0x07 },
		{ 0x90, 0x90 },
	};

	// UNIEL and the arcade give the GRD of advancing in Mv_AuraKanriObject, so the engine would give it a second time.
	constexpr CodeVariantRule::Variant<2> kScriptedPush = {
		{ 0x74, 0x17 },
		{ 0xeb, 0x17 },
	};

	// Hitstop of a counter: UNI2 multiplies by 1.3, the arcade does value * 2 + 3 for kind 1 and value * 1.5 + 1 for kind 2.
	constexpr CodeVariantRule::Variant<32> kCounterStop = {
		{ 0x85, 0xd2, 0x74, 0x05, 0x89, 0x56, 0x34, 0xeb, 0x17, 0x6b, 0xc9, 0x0d, 0xb8, 0x67, 0x66, 0x66,
		  0x66, 0xf7, 0xe9, 0xc1, 0xfa, 0x02, 0x8b, 0xc2, 0xc1, 0xe8, 0x1f, 0x03, 0xc2, 0x89, 0x46, 0x34 },
		{ 0x8b, 0x46, 0x2c, 0x83, 0xf8, 0x01, 0x75, 0x06, 0x8d, 0x44, 0x09, 0x03, 0xeb, 0x08, 0x8b, 0xc1,
		  0xd1, 0xf8, 0x8d, 0x44, 0x08, 0x01, 0x89, 0x46, 0x34, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 },
	};

	// [cl-r] and UNI2 bounce on the wall only a victim moving into it, the older games any victim that touches it.
	constexpr CodeVariantRule::Variant<6> kWallTouch = {
		{ 0x8b, 0x87, 0x34, 0x01, 0x00, 0x00 },
		{ 0x33, 0xc0, 0x90, 0x90, 0x90, 0x90 },
	};

	// Forward and back of an air recovery: the arcade goes by the side the victim faces, later games by the opponent's.
	constexpr CodeVariantRule::Variant<3> kRecoverForward = {
		{ 0x0f, 0x95, 0xc3 },
		{ 0xb3, 0x00, 0x90 },
	};
	constexpr CodeVariantRule::Variant<3> kRecoverBack = {
		{ 0x0f, 0x94, 0xc3 },
		{ 0xb3, 0x01, 0x90 },
	};

	// A speed cap of 1 means stop. Facing left it is mirrored to -1, which only UNI2 stops: the older games keep moving 1/128 px a frame.
	constexpr CodeVariantRule::Variant<2> kStopDrift = {
		{ 0x75, 0x02 },
		{ 0xeb, 0x02 },
	};

	// The CPU scripts refuse a jump farther than 60000, but the older games keep the distance in a signed 16 bit value,
	// which never gets there. UNI2 keeps 32 bits, so the same script gives up from 468 px on.
	constexpr CodeVariantRule::Variant<7> kJumpLength = {
		{ 0x99, 0x8b, 0xd8, 0x33, 0xda, 0x2b, 0xda },
		{ 0x99, 0x33, 0xc2, 0x2b, 0xc2, 0x98, 0x93 },
	};

	constexpr CodeVariantRule::Variant<5> kHitCounter = {
		{ 0xb9, 0x63, 0x00, 0x00, 0x00 },
		{ 0xb9, 0xe7, 0x03, 0x00, 0x00 },
	};

	// The arcade's stage is 2432 px wide; UNI2 takes the width from the stage list, 4096 in every entry.
	constexpr CodeVariantRule::Variant<6> kStageWidthAtLoad = {
		{ 0x8b, 0x87, 0x08, 0x02, 0x00, 0x00 },
		{ 0xb8, 0x80, 0x09, 0x00, 0x00, 0x90 },
	};
	constexpr CodeVariantRule::Variant<6> kStageWidth = {
		{ 0x8b, 0x80, 0x08, 0x02, 0x00, 0x00 },
		{ 0xb8, 0x80, 0x09, 0x00, 0x00, 0x90 },
	};
}
