#pragma once

#include <cstdint>

namespace LateDefence
{
	constexpr int kFighters = 2;
	constexpr int kLatestBlock = 20;
	constexpr int kLatestTech = 60;

	constexpr uint8_t kGuardStand = 1;
	constexpr uint8_t kGuardAir = 2;
	constexpr uint8_t kGuardCrouch = 4;

	constexpr uint8_t kButtonA = 1;
	constexpr uint8_t kButtonD = 8;

	struct Fighter
	{
		uint16_t pattern;
		int32_t x;
		uint8_t lever;
		uint8_t buttons;
		uint8_t incomingGuard;
		bool reacting;
		bool canBlock;
		bool airborne;
		bool untechableThrow;
	};

	struct Frame
	{
		int id;
		Fighter fighters[kFighters];
	};

	enum class Kind
	{
		None,
		Block,
		Tech
	};

	struct Notice
	{
		Kind kind;
		int frames;
	};

	struct Scene
	{
		bool online;
		bool training;
		bool replay;
	};

	bool AppliesTo(const Scene& scene);

	class History
	{
	public:
		History();

		void Push(const Frame& frame);
		Notice Check(int victim) const;

	private:
		static constexpr int kCapacity = 128;

		const Frame* Find(int id) const;
		bool PressedTech(int id, int victim) const;
		Notice CheckTech(int victim) const;
		Notice JudgeTech(int lastInTime, int victim) const;
		Notice CheckBlock(int victim) const;
		bool BlockedFirstAtNewest(int hitId, int victim) const;

		Frame m_frames[kCapacity];
		int m_newest;
	};
}
