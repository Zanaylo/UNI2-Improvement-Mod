#include "Game/Stages/BgGrade.h"

#include "Core/Profiler.h"
#include "Core/SpikeWatch.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Batch2D/EffectSources.h"
#include "D3D9/Device/DeviceHooks.h"
#include "Game/Display/CharaSmoothing.h"
#include "Game/Stages/Bbtag/BbtagDefaults.h"
#include "Game/Stages/Bbtag/BbtagStage.h"
#include "Game/Stages/BgShaderText.h"
#include "Game/Stages/BgVertexProbe.h"
#include "Game/Stages/ExtraStages.h"
#include "Game/Files/FbGameFolder.h"
#include "Game/Files/ModFiles.h"
#include "Game/Stages/StageLibrary.h"
#include "Game/Stages/StageKick.h"
#include "Game/Stages/StageOnce.h"
#include "Game/Stages/StageSampler.h"
#include "Game/Stages/StageSettings.h"
#include "Hooks/GameHook.h"
#include "Training/FrameStepper.h"

#include <Windows.h>
#include <d3d9.h>

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr const char* kSection = "StageColour";
constexpr const char* kGradeKey = "Grade";
constexpr const char* kGlowKey = "Glow";
constexpr const char* kOffKey = "Off";
constexpr const char* kStale = "Mods\\Shader\\sh_bgspeculer.txt";
constexpr int kLampRegister = 194;
constexpr int kLampSlots = BbtagStage::kLampSlots;
constexpr int kLampRamps = 512;
constexpr int kFlipSlots = BbtagStage::kFlipSlots;
constexpr int kFlipRegister = BbtagStage::kFlipRegister;
constexpr size_t kFlipFrames = 1 << 20;
constexpr float kLampFull = 1000.0f;
constexpr int kBlackRegister = 220;
constexpr int kContrastRegister = 221;
constexpr int kFlowRegister = 222;
constexpr int kFlowHighRegister = 210;
constexpr int kFlowSlots = BbtagStage::kFlowSlots;
constexpr int kFlowBank = 8;
constexpr int kFirstRegister = kLampRegister;
constexpr int kRegisters = kFlowRegister - kFirstRegister + kFlowBank / 4;
constexpr int kLampFirst = 4 * (kLampRegister - kFirstRegister);
constexpr int kLiftFirst = 4 * (kBlackRegister - kFirstRegister);
constexpr int kContrastFirst = 4 * (kContrastRegister - kFirstRegister);
constexpr int kFlowFirst = 4 * (kFlowRegister - kFirstRegister);
constexpr int kFlowHighFirst = 4 * (kFlowHighRegister - kFirstRegister);

constexpr int FlowAt(int slot)
{
	return slot < kFlowBank ? kFlowFirst + slot : kFlowHighFirst + slot - kFlowBank;
}
constexpr int kSetPixelShaderConstantF = 109;
constexpr int kSetVertexShaderConstantF = 94;
constexpr int kSetRenderState = 57;
constexpr int kDestBlend = 20;
constexpr int kBlendOne = 2;
constexpr float kSameGrade = 0.0005f;
constexpr long kReported = 8;

using CreateEffect_t = HRESULT(WINAPI*)(void*, const void*, UINT, const void*, void*, DWORD,
	void*, void**, void**);

using SetRenderState_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,
	D3DRENDERSTATETYPE, DWORD);
using SetPixelShaderConstantF_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT,
	const float*, UINT);
using SetVertexShaderConstantF_t = SetPixelShaderConstantF_t;

GameHook<CreateEffect_t> g_createEffectHook("D3DXCreateEffect");
GameHook<SetPixelShaderConstantF_t> g_setPixelShaderConstantFHook("SetPixelShaderConstantF");
GameHook<SetRenderState_t> g_setRenderStateHook("SetRenderState");
GameHook<SetVertexShaderConstantF_t> g_setVertexShaderConstantFHook("SetVertexShaderConstantF");

bool From(const std::string& game, FbGameFolder::Game source)
{
	return game == FbGameFolder::Name(source);
}

bool Arcsys(const std::string& game)
{
	return FbGameFolder::IsArcsys(FbGameFolder::FromName(game.c_str()));
}

const BbtagDefaults::Look* BbtagLook(const StageLibrary::Entry& entry)
{
	return BbtagDefaults::Of(FbGameFolder::FromName(entry.game.c_str()), entry.folder);
}

bool Flows(int stage)
{
	StageLibrary::Entry entry = {};

	return StageLibrary::Of(stage, entry) && (Arcsys(entry.game) || From(entry.game, FbGameFolder::Game_MBAA));
}

char g_status[224] = "UNI2's curve, unchanged";
volatile long g_altered = 0;
volatile long g_flowing = 0;
volatile long g_lighting = 0;
volatile long g_fading = 0;
volatile long g_touched = 0;
volatile long g_reached = 0;
volatile long g_dirty = 1;
volatile long g_effects = 0;
volatile long g_flipping = 0;
int g_stage = -1;

std::map<int, BgGrade::Grade> g_cache;
std::map<int, float> g_glowCache;
std::map<int, bool> g_offCache;

struct Registers
{
	float value[4 * kRegisters];

	Registers()
	{
		for (int i = 0; i < 4 * kRegisters; ++i)
			value[i] = 1.0f;

		for (int i = 0; i < 3; ++i)
		{
			value[kLiftFirst + i] = BgGrade::kGameLift;
			value[kContrastFirst + i] = BgGrade::kGameContrast;
		}

		value[kLiftFirst + 3] = 0.0f;

		for (int i = 0; i < kFlowSlots; ++i)
			value[FlowAt(i)] = 0.0f;
	}
};

Registers g_registers;
float* const g_live = g_registers.value;

struct Lamp
{
	int loop;
	int from;
	int ramps;
	int at[kLampRamps];
	int target[kLampRamps];
	int frames[kLampRamps];
};

int LampFrame(const Lamp& lamp, int frame)
{
	if (frame < lamp.loop)
		return frame;

	const int from = lamp.from > 0 && lamp.from < lamp.loop ? lamp.from : 0;

	return from + (frame - from) % (lamp.loop - from);
}

float LampAt(const Lamp& lamp, int frame)
{
	if (lamp.loop < 1 || lamp.ramps < 1)
		return 1.0f;

	const int at = LampFrame(lamp, frame < 0 ? 0 : frame);

	float held = static_cast<float>(lamp.target[lamp.ramps - 1]) / kLampFull;
	float value = held;

	for (int i = 0; i < lamp.ramps; ++i)
	{
		if (lamp.at[i] > at)
			break;

		const float target = static_cast<float>(lamp.target[i]) / kLampFull;
		const int step = at - lamp.at[i];
		const int span = lamp.frames[i];

		value = step >= span ? target
			: held + (target - held) * (static_cast<float>(step) / span);
		held = target;
	}

	return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

float g_rate[kFlowSlots] = {};
float g_glow = 1.0f;
Lamp g_lamp[kLampSlots] = {};
int g_frame = 0;
volatile long g_engineClock = 0;
volatile long g_paintOrder = 0;

int Clock()
{
	if (InterlockedCompareExchange(&g_engineClock, 0, 0) == 0 || !StageSampler::Ticking())
		return g_frame;

	return static_cast<int>(StageSampler::Clock() & 0x7fffffffu);
}
std::vector<BbtagScript::Flip> g_flips;
float g_flipLive[4 * kFlipSlots] = {};

bool Owning()
{
	return InterlockedCompareExchange(&g_altered, 0, 0) != 0
		|| InterlockedCompareExchange(&g_flowing, 0, 0) != 0
		|| InterlockedCompareExchange(&g_lighting, 0, 0) != 0
		|| InterlockedCompareExchange(&g_fading, 0, 0) != 0;
}

void Upload()
{
	IDirect3DDevice9* const device = DeviceHooks::GetDevice();

	if (device == nullptr || !g_setPixelShaderConstantFHook.IsLive())
		return;

	g_setPixelShaderConstantFHook.Original()(device, kFirstRegister, g_live, kRegisters);
}

void Assert()
{
	if (!Owning())
		return;

	Upload();
}

void Lamps()
{
	if (InterlockedCompareExchange(&g_lighting, 0, 0) == 0)
		return;

	for (int i = 0; i < kLampSlots; ++i)
		g_live[kLampFirst + i] = LampAt(g_lamp[i], Clock());
}

bool Flipping()
{
	return InterlockedCompareExchange(&g_flipping, 0, 0) != 0;
}

void UploadFlips()
{
	IDirect3DDevice9* const device = DeviceHooks::GetDevice();

	if (device == nullptr || !g_setVertexShaderConstantFHook.IsLive())
		return;

	g_setVertexShaderConstantFHook.Original()(device, kFlipRegister, g_flipLive, kFlipSlots);
}

void Flips()
{
	if (!Flipping())
		return;


	for (size_t i = 0; i < g_flips.size(); ++i)
	{
		const BbtagScript::Flip& flip = g_flips[i];
		float* const slot = g_flipLive + 4 * i;

		if (flip.frame.empty())
			continue;

		const int shown = flip.frame[static_cast<size_t>(Clock()) % flip.frame.size()];
		const bool known = shown >= 0 && static_cast<size_t>(4 * shown + 3) < flip.rects.size();

		for (int k = 0; k < 4; ++k)
			slot[k] = known ? flip.rects[4 * shown + k] : 0.0f;
	}

	UploadFlips();
}

void Flow()
{
	if (InterlockedCompareExchange(&g_flowing, 0, 0) == 0)
		return;

	for (int i = 0; i < kFlowSlots; ++i)
	{
		if (g_rate[i] == 0.0f)
			continue;

		float& offset = g_live[FlowAt(i)];
		offset += g_rate[i];

		while (offset >= 1.0f)
			offset -= 1.0f;

		while (offset <= -1.0f)
			offset += 1.0f;
	}
}

struct Note
{
	float rate[kFlowSlots];
	Lamp lamp[kLampSlots];
	bool flowing;
	bool lighting;
	bool fading;
	bool engineClock;
	bool paintOrder;
};

std::vector<double> Numbers(const char* line)
{
	std::vector<double> out;
	const char* at = strchr(line, '[');

	while (at != nullptr)
	{
		const char* const start = at + 1;
		char* stop = nullptr;
		const double value = strtod(start, &stop);

		if (stop == start)
			break;

		out.push_back(value);
		at = strchr(stop, ',');
	}

	return out;
}

void ReadFlip(const char* line, std::vector<BbtagScript::Flip>& flips)
{
	const int slot = atoi(strstr(line, "Flip") + 4);

	if (slot < 0 || slot >= kFlipSlots)
		return;

	if (flips.size() <= static_cast<size_t>(slot))
		flips.resize(static_cast<size_t>(slot) + 1);

	BbtagScript::Flip& flip = flips[static_cast<size_t>(slot)];
	const std::vector<double> values = Numbers(line);

	if (strstr(line, "Rects") != nullptr)
	{
		flip.rects.clear();

		for (const double value : values)
			flip.rects.push_back(static_cast<float>(value));

		return;
	}

	flip.frame.clear();

	for (size_t i = 0; i + 1 < values.size() && flip.frame.size() < kFlipFrames; i += 2)
	{
		const double wanted = values[i + 1] < 0.0 ? 0.0 : values[i + 1];
		const size_t room = kFlipFrames - flip.frame.size();
		const size_t run = static_cast<size_t>(wanted) < room ? static_cast<size_t>(wanted) : room;

		flip.frame.insert(flip.frame.end(), run, static_cast<int>(values[i]));
	}
}

bool ReadWhole(const std::string& path, std::string& out)
{
	out.clear();

	FILE* handle = nullptr;

	if (fopen_s(&handle, path.c_str(), "rb") != 0 || handle == nullptr)
		return false;

	char chunk[4096] = {};
	size_t read = 0;

	while ((read = fread(chunk, 1, sizeof(chunk), handle)) > 0)
		out.append(chunk, read);

	fclose(handle);
	return true;
}


void ReadLamp(const char* line, Note& note)
{
	const char* const digits = strpbrk(line, "0123456789");

	if (digits == nullptr)
		return;

	const int slot = atoi(digits);

	if (slot < 0 || slot >= kLampSlots)
		return;

	if (strstr(line, "From") != nullptr)
	{
		const char* const equals = strchr(line, '=');

		note.lamp[slot].from = equals == nullptr ? 0 : atoi(equals + 1);
		return;
	}

	const char* open = strchr(line, '[');

	if (open == nullptr)
		return;

	Lamp& lamp = note.lamp[slot];
	lamp.loop = atoi(open + 1);
	lamp.ramps = 0;

	open = strchr(open + 1, ',');

	while (open != nullptr && lamp.ramps < kLampRamps)
	{
		const int at = atoi(open + 1);
		open = strchr(open + 1, ',');

		if (open == nullptr)
			break;

		const int target = atoi(open + 1);
		open = strchr(open + 1, ',');

		if (open == nullptr)
			break;

		lamp.at[lamp.ramps] = at;
		lamp.target[lamp.ramps] = target;
		lamp.frames[lamp.ramps] = atoi(open + 1);
		++lamp.ramps;

		open = strchr(open + 1, ',');
	}

	note.lighting = note.lighting || lamp.ramps > 0;
}

void ReadRates(const char* line, Note& note)
{
	const char* open = strchr(line, '[');

	if (open == nullptr)
		return;

	for (int i = 0; i < kFlowSlots && open != nullptr; ++i)
	{
		note.rate[i] = static_cast<float>(atof(open + 1));
		note.flowing = note.flowing || note.rate[i] != 0.0f;
		open = strchr(open + 1, ',');
	}
}

bool ReadNote(int stage, Note& note, std::vector<BbtagScript::Flip>& flips, std::vector<int>& once,
	std::vector<int>& kick)
{
	memset(&note, 0, sizeof(note));
	flips.clear();
	once.clear();
	kick.clear();

	const std::string folder = StageLibrary::FolderOf(stage);
	std::string text;

	if (folder.empty() || !ReadWhole(folder + "\\stage.txt", text))
		return false;

	for (size_t at = 0; at < text.size();)
	{
		size_t stop = text.find('\n', at);

		if (stop == std::string::npos)
			stop = text.size();

		const std::string held = text.substr(at, stop - at);
		const char* const line = held.c_str();
		at = stop + 1;

		if (strstr(line, "Flip") != nullptr)
		{
			ReadFlip(line, flips);
			continue;
		}

		if (strncmp(line, "Once", 4) == 0)
		{
			for (double value : Numbers(line))
				once.push_back(static_cast<int>(value));

			continue;
		}

		if (strncmp(line, "Kick", 4) == 0)
		{
			for (double value : Numbers(line))
				kick.push_back(static_cast<int>(value));

			continue;
		}

		if (strstr(line, "PaintOrder") != nullptr)
		{
			const char* const equals = strchr(line, '=');

			note.paintOrder = equals != nullptr && atoi(equals + 1) != 0;
			continue;
		}

		if (strstr(line, "EngineClock") != nullptr)
		{
			const char* const equals = strchr(line, '=');

			note.engineClock = equals != nullptr && atoi(equals + 1) != 0;
			continue;
		}

		if (strstr(line, "VertexAlpha") != nullptr)
		{
			const char* const equals = strchr(line, '=');

			note.fading = equals != nullptr && atoi(equals + 1) != 0;
			continue;
		}

		if (strstr(line, "Flow") != nullptr)
		{
			ReadRates(line, note);
			continue;
		}

		if (strstr(line, "Lamp") != nullptr)
			ReadLamp(line, note);
	}

	return true;
}

bool Same(float one, float other)
{
	const float apart = one - other;

	return apart > -kSameGrade && apart < kSameGrade;
}

bool Rewrite(const char* source, size_t bytes, std::string& out)
{
	const std::string text(source, bytes);

	if (!BgShaderText::IsBackground(text))
		return false;

	BgShaderText::Result result = {};

	if (!BgShaderText::Rewrite(text, kBlackRegister, kContrastRegister, kFlowRegister,
		kFlowHighRegister, kLampRegister, BgGrade::kGameLift, out, result))
	{
		const std::string assignment = BgShaderText::Assignment(text);

		LOG("BgGrade: the background shader reads '%s' and the mod did not know how to open it",
			assignment.empty() ? "(no out_color.rgb assignment)" : assignment.c_str());

		return false;
	}

	sprintf_s(g_status, "on, in the stage shader (%d lift, %d contrast, %d flow, "
		"%d fade)", result.black, result.contrast, result.flow, result.fade);

	LOG("BgGrade: %s", g_status);
	return true;
}

HRESULT CompileEffect(void* device, const void* source, UINT bytes, const void* defines, void* include, DWORD flags,
	void* pool, void** effect, void** errors)
{
	const HRESULT result = g_createEffectHook.Original()(device, source, bytes, defines, include, flags, pool, effect, errors);

	if (SUCCEEDED(result) && effect != nullptr)
		EffectSources::Note(*effect, source, bytes, defines);

	return result;
}

HRESULT CreateEffectGraded(void* device, const void* source, UINT bytes,
	const void* defines, void* include, DWORD flags, void* pool, void** effect, void** errors)
{
	const long seen = InterlockedIncrement(&g_effects);

	if (seen <= 16)
		LOG("BgGrade: effect %ld compiled, %u byte(s)", seen, bytes);

	std::string rewritten;

	if (source != nullptr && bytes != 0
		&& Rewrite(static_cast<const char*>(source), bytes, rewritten))
	{
		const HRESULT graded = CompileEffect(device, rewritten.data(),
			static_cast<UINT>(rewritten.size()), defines, include, flags, pool, effect, errors);

		if (SUCCEEDED(graded))
		{
			InterlockedExchange(&g_reached, 1);
			return graded;
		}

		strncpy_s(g_status, "the changed stage shader did not compile, so the game's shader is "
			"used", _TRUNCATE);

		LOG("BgGrade: %s", g_status);
	}

	if (source != nullptr && bytes != 0 && CharaSmoothing::Rewrite(static_cast<const char*>(source), bytes, rewritten))
	{
		const HRESULT smoothed = CompileEffect(device, rewritten.data(),
			static_cast<UINT>(rewritten.size()), defines, include, flags, pool, effect, errors);

		CharaSmoothing::NoteCompiled(SUCCEEDED(smoothed));

		if (SUCCEEDED(smoothed))
			return smoothed;
	}

	return CompileEffect(device, source, bytes, defines, include, flags, pool, effect, errors);
}

HRESULT WINAPI HookedCreateEffect(void* device, const void* source, UINT bytes,
	const void* defines, void* include, DWORD flags, void* pool, void** effect, void** errors)
{
	const int64_t began = Profiler::Now();
	const HRESULT result = CreateEffectGraded(device, source, bytes, defines, include, flags, pool, effect, errors);
	SpikeWatch::Add(SpikeReport::Cost_EffectCompile, Profiler::Now() - began);

	return result;
}

HRESULT STDMETHODCALLTYPE HookedSetRenderState(IDirect3DDevice9* device,
	D3DRENDERSTATETYPE state, DWORD value)
{
	if (state == D3DRS_ZWRITEENABLE && InterlockedCompareExchange(&g_paintOrder, 0, 0) != 0)
		return g_setRenderStateHook.Original()(device, state, FALSE);

	const HRESULT result = g_setRenderStateHook.Original()(device, state, value);

	if (state != kDestBlend || !g_setPixelShaderConstantFHook.IsLive() || !Owning())
		return result;

	const float wanted = value == kBlendOne ? g_glow : 1.0f;

	if (g_live[kContrastFirst + 3] == wanted)
		return result;

	g_live[kContrastFirst + 3] = wanted;
	g_setPixelShaderConstantFHook.Original()(device, kContrastRegister, g_live + kContrastFirst, 1);

	return result;
}

bool Overlaps(UINT start, UINT count, UINT keptStart, UINT keptCount)
{
	return start < keptStart + keptCount && start + count > keptStart;
}

HRESULT Overlaid(SetPixelShaderConstantF_t original, IDirect3DDevice9* device, UINT start,
	const float* data, UINT count, UINT keptStart, UINT keptCount, const float* kept)
{
	const UINT stop = start + count;
	const UINT keptStop = keptStart + keptCount;
	const UINT first = start > keptStart ? start : keptStart;
	const UINT last = stop < keptStop ? stop : keptStop;
	HRESULT result = D3D_OK;

	if (start < first)
		result = original(device, start, data, first - start);

	const HRESULT mine = original(device, first, kept + 4 * (first - keptStart), last - first);

	if (last < stop)
		result = original(device, last, data + 4 * (last - start), stop - last);

	return FAILED(result) ? result : mine;
}

HRESULT STDMETHODCALLTYPE HookedSetPixelShaderConstantF(IDirect3DDevice9* device, UINT start,
	const float* data, UINT count)
{
	if (!Owning() || !Overlaps(start, count, kFirstRegister, kRegisters))
		return g_setPixelShaderConstantFHook.Original()(device, start, data, count);

	const long seen = InterlockedIncrement(&g_touched);

	if (seen <= kReported)
		LOG("BgGrade: the game wrote c%u..c%u, so the mod kept its values there", start, start + count - 1);

	BgVertexProbe::Arm();

	return Overlaid(g_setPixelShaderConstantFHook.Original(), device, start, data, count,
		kFirstRegister, kRegisters, g_live);
}

HRESULT STDMETHODCALLTYPE HookedSetVertexShaderConstantF(IDirect3DDevice9* device, UINT start,
	const float* data, UINT count)
{
	if (!Flipping() || !Overlaps(start, count, kFlipRegister, kFlipSlots))
		return g_setVertexShaderConstantFHook.Original()(device, start, data, count);

	return Overlaid(g_setVertexShaderConstantFHook.Original(), device, start, data, count,
		kFlipRegister, kFlipSlots, g_flipLive);
}

}

bool BgGrade::Initialize()
{
	const std::string stale = GetModRootPath(kStale);

	if (GetFileAttributesA(stale.c_str()) != INVALID_FILE_ATTRIBUTES && DeleteFileA(stale.c_str()))
	{
		ModFiles::Rescan();

		LOG("BgGrade: removed %s, which an older build wrote and which hid the live curve",
			stale.c_str());
	}

	const HMODULE compiler = GetModuleHandleA("d3dx9_42.dll");
	void* const entry = compiler == nullptr
		? nullptr : reinterpret_cast<void*>(GetProcAddress(compiler, "D3DXCreateEffect"));

	if (entry == nullptr || !g_createEffectHook.Install(entry, &HookedCreateEffect))
	{
		strncpy_s(g_status, "the shader compiler could not be hooked, so the stage keeps the "
			"UNI2's colours", _TRUNCATE);
		LOG("BgGrade: %s", g_status);
		return false;
	}

	LOG("BgGrade: the effect compiler is hooked and armed");
	return true;
}

void BgGrade::Attach(IDirect3DDevice9* device)
{
	if (device == nullptr || g_setPixelShaderConstantFHook.IsLive())
		return;

	void** const vtable = *reinterpret_cast<void***>(device);

	g_setPixelShaderConstantFHook.Install(vtable[kSetPixelShaderConstantF], &HookedSetPixelShaderConstantF);

	g_setRenderStateHook.Install(vtable[kSetRenderState], &HookedSetRenderState);

	g_setVertexShaderConstantFHook.Install(vtable[kSetVertexShaderConstantF],
		&HookedSetVertexShaderConstantF);
}

BgGrade::Grade BgGrade::DefaultOf(int stage)
{
	StageLibrary::Entry entry = {};

	if (!StageLibrary::Of(stage, entry))
		return Grade{ kGameLift, kGameContrast };

	if (From(entry.game, FbGameFolder::Game_DFCI))
		return Grade{ kDfciLift, kDfciContrast };

	if (From(entry.game, FbGameFolder::Game_UNIEL))
		return Grade{ kUnielLift, kUnielContrast };

	if (From(entry.game, FbGameFolder::Game_MBAA))
		return Grade{ kMbaaLift, kMbaaContrast };

	const BbtagDefaults::Look* const look = BbtagLook(entry);

	if (look != nullptr)
		return Grade{ kBbtagLift, look->contrast };

	if (From(entry.game, FbGameFolder::Game_P4U2))
		return Grade{ kBbtagLift, kP4u2Contrast };

	if (Arcsys(entry.game))
		return Grade{ kBbtagLift, kBbtagContrast };

	return Grade{ kGameLift, kGameContrast };
}

BgGrade::Grade BgGrade::Of(int stage)
{
	const std::map<int, Grade>::const_iterator known = g_cache.find(stage);

	if (known != g_cache.end())
		return known->second;

	const Grade measured = DefaultOf(stage);

	const std::string stored = StageSettings::Read(stage, kSection, kGradeKey);

	float lift = 0.0f;
	float contrast = 0.0f;
	float wasLift = 0.0f;
	float wasContrast = 0.0f;
	const int read = sscanf_s(stored.c_str(), "%f,%f,%f,%f", &lift, &contrast, &wasLift,
		&wasContrast);

	if (read == 4 && Same(wasLift, measured.lift) && Same(wasContrast, measured.contrast))
	{
		const Grade kept = { lift, contrast };

		g_cache[stage] = kept;
		return kept;
	}

	if (!stored.empty())
	{
		StageSettings::Write(stage, kSection, kGradeKey, std::string());

		LOG("BgGrade: stage %d carried '%s', which was stored against a colour the mod no longer "
			"measures, so the stage takes the table's %.3f, %.3f instead", stage, stored.c_str(),
			measured.lift, measured.contrast);
	}

	g_cache[stage] = measured;
	return measured;
}

void BgGrade::Set(int stage, const Grade& grade)
{
	const Grade measured = DefaultOf(stage);

	char value[64] = {};
	sprintf_s(value, "%.4f,%.4f,%.4f,%.4f", grade.lift, grade.contrast, measured.lift,
		measured.contrast);

	StageSettings::Write(stage, kSection, kGradeKey, value);

	g_cache[stage] = grade;
	InterlockedExchange(&g_dirty, 1);
	FrameStepper::RequestRepaint();
}

void BgGrade::Forget(int stage)
{
	StageSettings::Write(stage, kSection, kGradeKey, std::string());
	StageSettings::Write(stage, kSection, kGlowKey, std::string());

	g_cache.erase(stage);
	g_glowCache.erase(stage);

	InterlockedExchange(&g_dirty, 1);
}

void BgGrade::Update()
{
	if (InterlockedCompareExchange(&g_reached, 0, 0) == 0)
		return;

	++g_frame;
	Flow();
	Lamps();
	Flips();
	Assert();

	const int number = ExtraStages::DrawnStage();

	if (number < 0)
		return;

	const int loaded = StageLibrary::IdForSlot(number);
	const int stage = loaded < 0 ? number : loaded;
	const int held = g_stage;
	const long dirty = InterlockedExchange(&g_dirty, 0);

	if (stage == g_stage && dirty == 0)
		return;

	if (stage != g_stage)
	{
		LOG("BgGrade: the stage the game draws changed to %d", number);
		g_cache.erase(stage);
	}

	g_stage = stage;

	const bool off = IsOff(stage);
	const Grade grade = off ? Grade{ kGameLift, kGameContrast } : Of(stage);
	g_glow = off ? kGameGlow : GlowOf(stage);

	for (int i = 0; i < 3; ++i)
	{
		g_live[kLiftFirst + i] = grade.lift;
		g_live[kContrastFirst + i] = grade.contrast;
	}

	const bool untouched = grade.lift == kGameLift && grade.contrast == kGameContrast
		&& g_glow == kGameGlow;

	InterlockedExchange(&g_altered, untouched ? 0 : 1);

	if (untouched)
		Upload();

	if (stage != held)
	{
		static Note note;
		std::vector<BbtagScript::Flip> flips;
		std::vector<int> once;
		std::vector<int> kick;
		const bool read = ReadNote(stage, note, flips, once, kick);

		StageOnce::Hold(once);
		StageKick::Hold(kick);
		const bool flowing = read && note.flowing && Flows(stage);
		const bool fading = read && note.fading;

		for (int i = 0; i < kFlowSlots; ++i)
		{
			g_rate[i] = flowing ? note.rate[i] : 0.0f;
			g_live[FlowAt(i)] = 0.0f;
		}

		const bool lighting = read && note.lighting;

		g_frame = 0;
		InterlockedExchange(&g_engineClock, read && note.engineClock ? 1 : 0);
		InterlockedExchange(&g_paintOrder, read && note.paintOrder ? 1 : 0);

		if (read && note.paintOrder)
			LOG("BgGrade: stage %d is painted in draw order, so it writes no depth", stage);

		if (read && note.engineClock)
			LOG("BgGrade: stage %d runs its flipbooks and lamps on the stage animation clock", stage);

		for (int i = 0; i < kLampSlots; ++i)
		{
			g_lamp[i] = lighting ? note.lamp[i] : Lamp{};
			g_live[kLampFirst + i] = 1.0f;
		}

		InterlockedExchange(&g_lighting, lighting ? 1 : 0);

		const bool flipping = read && !flips.empty() && Flows(stage);

		InterlockedExchange(&g_flipping, 0);
		g_flips.swap(flips);
		memset(g_flipLive, 0, sizeof(g_flipLive));
		InterlockedExchange(&g_flipping, flipping ? 1 : 0);

		if (flipping)
			LOG("BgGrade: stage %d plays %d sprite(s) through the vertex shader", stage,
				static_cast<int>(g_flips.size()));

		g_live[kLiftFirst + 3] = fading ? 1.0f : 0.0f;

		InterlockedExchange(&g_flowing, flowing ? 1 : 0);
		InterlockedExchange(&g_fading, fading ? 1 : 0);

		if (flowing)
			LOG("BgGrade: stage %d scrolls %d surface(s) from its stage.txt", stage,
				static_cast<int>(std::count_if(g_rate, g_rate + kFlowSlots,
					[](float r) { return r != 0.0f; })));

		if (fading)
			LOG("BgGrade: stage %d asks for its vertex alpha, so the background shader takes "
				"it from the mesh as well as from the texture", stage);
	}
}

int BgGrade::Scrolling()
{
	if (InterlockedCompareExchange(&g_flowing, 0, 0) == 0)
		return 0;

	int live = 0;

	for (float rate : g_rate)
		live += rate != 0.0f ? 1 : 0;

	return live;
}

bool BgGrade::Reached()
{
	return InterlockedCompareExchange(&g_reached, 0, 0) != 0;
}

float BgGrade::DefaultGlowOf(int stage)
{
	StageLibrary::Entry entry = {};

	if (!StageLibrary::Of(stage, entry))
		return kGameGlow;

	if (From(entry.game, FbGameFolder::Game_DFCI))
		return kDfciGlow;

	const BbtagDefaults::Look* const look = BbtagLook(entry);

	if (look != nullptr)
		return look->glow;

	return Arcsys(entry.game) ? kBbtagGlow : kGameGlow;
}

float BgGrade::GlowOf(int stage)
{
	const std::map<int, float>::const_iterator known = g_glowCache.find(stage);

	if (known != g_glowCache.end())
		return known->second;

	float glow = DefaultGlowOf(stage);

	const std::string stored = StageSettings::Read(stage, kSection, kGlowKey);

	if (!stored.empty())
	{
		const float kept = static_cast<float>(atof(stored.c_str()));

		if (kept >= 0.0f && kept <= 4.0f)
			glow = kept;
	}

	g_glowCache[stage] = glow;

	return glow;
}

void BgGrade::SetGlow(int stage, float glow)
{
	if (glow < 0.0f || glow > 4.0f)
		return;

	g_glowCache[stage] = glow;

	char value[32] = {};
	sprintf_s(value, "%.3f", glow);
	StageSettings::Write(stage, kSection, kGlowKey, value);

	InterlockedExchange(&g_dirty, 1);
}

bool BgGrade::IsOff(int stage)
{
	const std::map<int, bool>::const_iterator known = g_offCache.find(stage);

	if (known != g_offCache.end())
		return known->second;

	const bool off = atoi(StageSettings::Read(stage, kSection, kOffKey).c_str()) != 0;

	g_offCache[stage] = off;

	return off;
}

void BgGrade::SetOff(int stage, bool off)
{
	g_offCache[stage] = off;

	StageSettings::Write(stage, kSection, kOffKey, off ? "1" : "");

	InterlockedExchange(&g_dirty, 1);
	FrameStepper::RequestRepaint();
}

const char* BgGrade::StatusText()
{
	return g_status;
}
