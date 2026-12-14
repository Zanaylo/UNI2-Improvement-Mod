#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Plays a combo on the Training's home side frame by frame from a set start and reports which moves
// came out and whether the combo held (uni2.training).
namespace ComboRunner
{
	enum class StepKind : uint8_t
	{
		Move,
		Hold,
		Release,
		Idle,
	};

	// Lever as numpad facing right (0 = neutral), buttons A=1 B=2 C=4 D=8.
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
		// Buttons kept down after the input ("2[C]") for holdFrames, 0 = until a Release step.
		uint8_t holdMask = 0;
		int holdFrames = 0;
		int delay = 0;
		// Input lead frames before the free frame, which comes gap ticks after the previous move started.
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
		// Without steps: recorded input played as it was, lever in screen directions.
		std::vector<Frame> tape;
		int expectHits = 0;
		// Both sides at these kPlayerDataBaseX instead of position.
		bool exact = false;
		int homeX = 0;
		int dummyX = 0;
		// GRD units (GrdWatch::ReadGrd) at the start, -1 = leave it.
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
		// Ticks from the previous move's start to the free frame this step waited for.
		int gap = -1;
	};

	struct Status
	{
		Phase phase = Phase::Idle;
		bool played = false;
		bool verified = false;
		bool dropped = false;
		// verified, not_started, not_free, combo_broke, last_missed, no_hit, stopped, replaced, left_training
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
		// First tick the side could act or cancel after its previous move, -1 = unknown.
		int freeTick;
		bool air;
	};

	// lever follows the facing (6 = forward), absLever is in screen directions.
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

	// nullptr, or why the runner cannot start here: unsupported_build, online, replay, not_training.
	const char* BlockedReason();

	bool Start(const Request& request, std::string& outError);
	void Stop();
	bool IsBusy();
	Status Snapshot();

	int Drain(int side, MoveEvent* out, int max);
	int DrainInputs(int side, InputEvent* out, int max);
	bool ReadPlayer(int side, PlayerInfo& out);
	ComboInfo ReadCombo();

	// Game thread, every battle tick: before PlayerControl::OnFrameUpdate and after the game update.
	void BeforeTick();
	void AfterTick();
}
