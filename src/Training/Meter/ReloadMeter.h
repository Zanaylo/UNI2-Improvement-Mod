#pragma once

namespace ReloadMeter
{
	constexpr int kPlayers = 2;
	constexpr int kCharaEltnum = 11;
	constexpr int kWindowStart = 18;
	constexpr int kWindowCenter = 21;
	constexpr int kWindowEnd = 24;
	constexpr int kBarMaxFrame = 32;

	enum class Outcome
	{
		None,
		Hit,
		Early,
		Late,
		NoPress,
	};

	struct Attempt
	{
		Outcome outcome;
		int frame;
		int windowDelta;
		int recoveryDelta;
	};

	struct Snapshot
	{
		bool isEltnum;
		bool active;
		int currentFrame;
		int attempts;
		int hits;
		int pressedAttempts;
		int sumHitFrame;
		int sumPressedFrame;
		int streak;
		int bestStreak;
		Attempt last;
	};

	void SampleFromGameThread();
	bool GetSnapshot(int player, Snapshot& out);
	void Reset();
}
