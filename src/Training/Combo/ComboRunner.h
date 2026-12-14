#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ComboRunner
{
	enum class StepKind : uint8_t
	{
		Move,
		Hold,
		Release,
		Idle,
	};

	struct Frame
	{
		uint8_t lever;
		uint8_t buttons;
	};

	struct Step
	{
		StepKind kind = StepKind::Move;
		std::vector<Frame> frames;
		uint8_t mask = 0;
		uint8_t holdMask = 0;
		int holdFrames = 0;
		int delay = 0;
		int lead = 0;
		int gap = 0;
		bool expectMove = true;
	};

	enum class Position : uint8_t
	{
		None,
		Center,
		Corner,
		CornerBack,
	};

	struct Request
	{
		bool reset = true;
		bool recovery = true;
		bool play = true;
		Position position = Position::None;
		bool homeOnLeft = true;
		int distance = 0;
		std::vector<Step> steps;
		std::vector<Frame> tape;
		int expectHits = 0;
		bool exact = false;
		int homeX = 0;
		int dummyX = 0;
		int homeGrd = -1;
		int dummyGrd = -1;
	};

	enum class Phase : uint8_t
	{
		Idle,
		Calibrating,
		Resetting,
		Placing,
		Settling,
		Running,
		Finishing,
		Done,
	};

	struct StepResult
	{
		bool fed = false;
		bool started = false;
		uint32_t command = 0;
		int fedTick = -1;
		int startTick = -1;
		int gap = -1;
	};

	struct Status
	{
		Phase phase = Phase::Idle;
		bool played = false;
		bool verified = false;
		bool dropped = false;
		std::string reason;
		int reasonStep = -1;
		int step = 0;
		int tick = 0;
		int hits = 0;
		int maxHits = 0;
		int damage = 0;
		int homeX = 0;
		int dummyX = 0;
		std::vector<StepResult> steps;
	};

	struct MoveEvent
	{
		uint32_t command;
		int tick;
		int hits;
		int freeTick;
		bool air;
	};

	struct InputEvent
	{
		int tick;
		uint8_t lever;
		uint8_t buttons;
		uint8_t absLever;
	};

	struct PlayerInfo
	{
		int x;
		int y;
		int facing;
		uint32_t command;
		uint16_t pattern;
		int baseX;
		int grd;
	};

	struct ComboInfo
	{
		bool active;
		int hits;
		int damage;
	};

	const char* BlockedReason();

	bool Start(const Request& request, std::string& outError);
	void Stop();
	bool IsBusy();
	Status Snapshot();

	int Drain(int side, MoveEvent* out, int max);
	int DrainInputs(int side, InputEvent* out, int max);
	bool ReadPlayer(int side, PlayerInfo& out);
	ComboInfo ReadCombo();

	void BeforeTick();
	void AfterTick();
}
