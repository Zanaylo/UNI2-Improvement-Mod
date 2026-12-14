#include "Addons/LuaHost.h"

#include "Training/Combo/ComboRunner.h"
#include "Training/Dummy/PlayerControl.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {

constexpr int kDrainMax = 64;
constexpr int kInputDrainMax = 1024;
constexpr lua_Integer kMaxSteps = 512;
constexpr lua_Integer kStepFramesMax = 600;
constexpr lua_Integer kTapeMax = 36000;

int FieldInt(lua_State* L, int table, const char* name, int fallback)
{
	lua_getfield(L, table, name);
	const int value = lua_isnumber(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : fallback;
	lua_pop(L, 1);
	return value;
}

bool FieldBool(lua_State* L, int table, const char* name, bool fallback)
{
	lua_getfield(L, table, name);
	const bool value = lua_isnil(L, -1) ? fallback : lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

std::string FieldString(lua_State* L, int table, const char* name)
{
	lua_getfield(L, table, name);
	const char* const text = lua_isstring(L, -1) ? lua_tostring(L, -1) : nullptr;
	std::string value = text != nullptr ? text : "";
	lua_pop(L, 1);
	return value;
}

std::vector<ComboRunner::Frame> FieldFrames(lua_State* L, int table, const char* name, lua_Integer max)
{
	std::vector<ComboRunner::Frame> frames;
	lua_getfield(L, table, name);

	if (lua_istable(L, -1))
	{
		const lua_Integer count = (std::min)(luaL_len(L, -1), max);

		for (lua_Integer i = 1; i <= count; ++i)
		{
			lua_rawgeti(L, -1, i);
			const int packed = lua_isnumber(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : 0;
			lua_pop(L, 1);

			const int lever = (packed >> 4) & 0x0f;
			frames.push_back({ static_cast<uint8_t>(lever == 5 || lever > 9 ? 0 : lever), static_cast<uint8_t>(packed & 0x0f) });
		}
	}

	lua_pop(L, 1);
	return frames;
}

ComboRunner::Position ParsePosition(const std::string& name)
{
	if (name == "center")
		return ComboRunner::Position::Center;
	if (name == "corner")
		return ComboRunner::Position::Corner;
	if (name == "corner_back")
		return ComboRunner::Position::CornerBack;

	return ComboRunner::Position::None;
}

ComboRunner::StepKind ParseKind(const std::string& name)
{
	if (name == "hold")
		return ComboRunner::StepKind::Hold;
	if (name == "release")
		return ComboRunner::StepKind::Release;
	if (name == "idle")
		return ComboRunner::StepKind::Idle;

	return ComboRunner::StepKind::Move;
}

bool ReadStep(lua_State* L, int table, ComboRunner::Step& out)
{
	out.kind = ParseKind(FieldString(L, table, "kind"));
	out.frames = FieldFrames(L, table, "frames", kStepFramesMax);
	out.mask = static_cast<uint8_t>(FieldInt(L, table, "mask", 0) & 0x0f);
	out.holdMask = static_cast<uint8_t>(FieldInt(L, table, "hold", 0) & 0x0f);
	out.holdFrames = FieldInt(L, table, "hold_frames", 0);
	out.delay = (std::max)(FieldInt(L, table, "delay", 0), 0);
	out.lead = FieldInt(L, table, "lead", 0);
	out.gap = FieldInt(L, table, "gap", 0);
	out.expectMove = FieldBool(L, table, "expect_move", out.kind == ComboRunner::StepKind::Move);

	if (out.kind == ComboRunner::StepKind::Release && out.frames.empty())
		out.frames.push_back({ 0, 0 });

	return out.kind != ComboRunner::StepKind::Move || !out.frames.empty();
}

const char* PhaseName(ComboRunner::Phase phase)
{
	switch (phase)
	{
	case ComboRunner::Phase::Calibrating: return "calibrating";
	case ComboRunner::Phase::Resetting: return "reset";
	case ComboRunner::Phase::Placing: return "placing";
	case ComboRunner::Phase::Settling: return "settling";
	case ComboRunner::Phase::Running: return "running";
	case ComboRunner::Phase::Finishing: return "finishing";
	case ComboRunner::Phase::Done: return "done";
	default: return "idle";
	}
}

void SetInt(lua_State* L, const char* name, lua_Integer value)
{
	lua_pushinteger(L, value);
	lua_setfield(L, -2, name);
}

void SetBool(lua_State* L, const char* name, bool value)
{
	lua_pushboolean(L, value ? 1 : 0);
	lua_setfield(L, -2, name);
}

int LuaTrainingBlocked(lua_State* L)
{
	const char* const reason = ComboRunner::BlockedReason();

	if (reason == nullptr)
		lua_pushnil(L);
	else
		lua_pushstring(L, reason);

	return 1;
}

int LuaTrainingHomeSide(lua_State* L)
{
	lua_pushinteger(L, PlayerControl::GetHomeSide());
	return 1;
}

int LuaTrainingStart(lua_State* L)
{
	luaL_checktype(L, 1, LUA_TTABLE);

	ComboRunner::Request request;
	request.reset = FieldBool(L, 1, "reset", true);
	request.recovery = FieldBool(L, 1, "recovery", true);
	request.play = FieldBool(L, 1, "play", true);
	request.position = ParsePosition(FieldString(L, 1, "position"));
	request.homeOnLeft = FieldBool(L, 1, "home_left", true);
	request.distance = FieldInt(L, 1, "distance", 0);
	request.homeGrd = FieldInt(L, 1, "home_grd", -1);
	request.dummyGrd = FieldInt(L, 1, "dummy_grd", -1);
	request.tape = FieldFrames(L, 1, "tape", kTapeMax);
	request.expectHits = FieldInt(L, 1, "expect_hits", 0);

	lua_getfield(L, 1, "exact");

	if (lua_istable(L, -1))
	{
		const int exact = lua_gettop(L);
		request.exact = true;
		request.homeX = FieldInt(L, exact, "home_x", 0);
		request.dummyX = FieldInt(L, exact, "dummy_x", 0);
		request.homeGrd = FieldInt(L, exact, "home_grd", -1);
		request.dummyGrd = FieldInt(L, exact, "dummy_grd", -1);
	}

	lua_pop(L, 1);
	lua_getfield(L, 1, "steps");

	if (lua_istable(L, -1))
	{
		const int steps = lua_gettop(L);
		const lua_Integer count = luaL_len(L, steps);

		if (count > kMaxSteps)
		{
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushstring(L, "too many steps");
			return 2;
		}

		for (lua_Integer i = 1; i <= count; ++i)
		{
			lua_rawgeti(L, steps, i);
			ComboRunner::Step step;

			if (lua_istable(L, -1) && !ReadStep(L, lua_gettop(L), step))
			{
				lua_pop(L, 2);
				lua_pushnil(L);
				lua_pushstring(L, "step without inputs");
				return 2;
			}

			if (lua_istable(L, -1))
				request.steps.push_back(std::move(step));

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);

	std::string error;

	if (!ComboRunner::Start(request, error))
	{
		lua_pushnil(L);
		lua_pushstring(L, error.c_str());
		return 2;
	}

	lua_pushboolean(L, 1);
	return 1;
}

int LuaTrainingStop(lua_State*)
{
	ComboRunner::Stop();
	return 0;
}

int LuaTrainingStatus(lua_State* L)
{
	const ComboRunner::Status status = ComboRunner::Snapshot();

	lua_createtable(L, 0, 14);
	lua_pushstring(L, PhaseName(status.phase));
	lua_setfield(L, -2, "phase");
	SetBool(L, "played", status.played);
	SetBool(L, "verified", status.verified);
	SetBool(L, "dropped", status.dropped);
	lua_pushstring(L, status.reason.c_str());
	lua_setfield(L, -2, "reason");
	SetInt(L, "reason_step", status.reasonStep + 1);
	SetInt(L, "step", status.step + 1);
	SetInt(L, "tick", status.tick);
	SetInt(L, "hits", status.hits);
	SetInt(L, "max_hits", status.maxHits);
	SetInt(L, "damage", status.damage);
	SetInt(L, "home_x", status.homeX);
	SetInt(L, "dummy_x", status.dummyX);

	lua_createtable(L, static_cast<int>(status.steps.size()), 0);

	for (size_t i = 0; i < status.steps.size(); ++i)
	{
		const ComboRunner::StepResult& result = status.steps[i];
		lua_createtable(L, 0, 5);
		SetBool(L, "fed", result.fed);
		SetBool(L, "started", result.started);
		SetInt(L, "command", result.command);
		SetInt(L, "fed_tick", result.fedTick);
		SetInt(L, "gap", result.gap);
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}

	lua_setfield(L, -2, "steps");
	return 1;
}

int LuaTrainingDrain(lua_State* L)
{
	const int side = static_cast<int>(luaL_checkinteger(L, 1));
	ComboRunner::MoveEvent events[kDrainMax] = {};
	const int count = ComboRunner::Drain(side, events, kDrainMax);

	lua_createtable(L, count, 0);

	for (int i = 0; i < count; ++i)
	{
		lua_createtable(L, 0, 5);
		SetInt(L, "command", events[i].command);
		SetInt(L, "tick", events[i].tick);
		SetInt(L, "hits", events[i].hits);
		SetInt(L, "free_tick", events[i].freeTick);
		SetBool(L, "air", events[i].air);
		lua_rawseti(L, -2, i + 1);
	}

	return 1;
}

int LuaTrainingDrainInputs(lua_State* L)
{
	std::vector<ComboRunner::InputEvent> inputs(kInputDrainMax);
	const int side = static_cast<int>(luaL_checkinteger(L, 1));
	const int count = ComboRunner::DrainInputs(side, inputs.data(), kInputDrainMax);

	lua_createtable(L, count, 0);

	for (int i = 0; i < count; ++i)
	{
		lua_createtable(L, 0, 4);
		SetInt(L, "tick", inputs[i].tick);
		SetInt(L, "lever", inputs[i].lever);
		SetInt(L, "buttons", inputs[i].buttons);
		SetInt(L, "abs", inputs[i].absLever);
		lua_rawseti(L, -2, i + 1);
	}

	return 1;
}

int LuaTrainingCombo(lua_State* L)
{
	const ComboRunner::ComboInfo combo = ComboRunner::ReadCombo();
	lua_createtable(L, 0, 3);
	SetBool(L, "active", combo.active);
	SetInt(L, "hits", combo.hits);
	SetInt(L, "damage", combo.damage);
	return 1;
}

int LuaTrainingPlayer(lua_State* L)
{
	const int side = static_cast<int>(luaL_checkinteger(L, 1));
	ComboRunner::PlayerInfo info = {};

	if (!ComboRunner::ReadPlayer(side, info))
	{
		lua_pushnil(L);
		return 1;
	}

	lua_createtable(L, 0, 7);
	SetInt(L, "x", info.x);
	SetInt(L, "y", info.y);
	SetInt(L, "facing", info.facing);
	SetInt(L, "command", info.command);
	SetInt(L, "pattern", info.pattern);
	SetInt(L, "base_x", info.baseX);
	SetInt(L, "grd", info.grd);
	return 1;
}

}

void LuaHost::RegisterTrainingBindings(lua_State* L)
{
	static const luaL_Reg kTraining[] = {
		{ "blocked", LuaTrainingBlocked },
		{ "home_side", LuaTrainingHomeSide },
		{ "start", LuaTrainingStart },
		{ "stop", LuaTrainingStop },
		{ "status", LuaTrainingStatus },
		{ "drain", LuaTrainingDrain },
		{ "drain_inputs", LuaTrainingDrainInputs },
		{ "combo", LuaTrainingCombo },
		{ "player", LuaTrainingPlayer },
		{ nullptr, nullptr }
	};

	lua_getglobal(L, "uni2");
	lua_newtable(L);
	luaL_setfuncs(L, kTraining, 0);
	lua_setfield(L, -2, "training");
	lua_pop(L, 1);
}
