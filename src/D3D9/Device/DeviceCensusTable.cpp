#include "D3D9/Device/DeviceCensusTable.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

using DeviceCensusTable::Caller;

constexpr int kOverflowSlot = DeviceCensusTable::kMaxScenes - 1;
constexpr uint32_t kHashMultiplier = 0x9e3779b1u;
constexpr int kValueTableMask = DeviceCensusTable::kMaxValues - 1;

static_assert((DeviceCensusTable::kMaxValues & kValueTableMask) == 0, "the value table is probed by mask");

template <typename... Positions>
constexpr uint32_t ArgBits(Positions... positions)
{
	return ((1u << positions) | ...);
}

struct MaskTable
{
	uint32_t masks[DeviceMethods::kCount] = {};
};

constexpr MaskTable BuildMasks()
{
	using namespace DeviceMethods;

	MaskTable table;
	table.masks[kSetDialogBoxMode] = ArgBits(0);
	table.masks[kCreateTexture] = ArgBits(0, 1, 2, 3, 4, 5);
	table.masks[kCreateVolumeTexture] = ArgBits(0, 1, 2, 3, 4, 5, 6);
	table.masks[kCreateCubeTexture] = ArgBits(0, 1, 2, 3, 4);
	table.masks[kCreateVertexBuffer] = ArgBits(0, 1, 2, 3);
	table.masks[kCreateIndexBuffer] = ArgBits(0, 1, 2, 3);
	table.masks[kCreateRenderTarget] = ArgBits(0, 1, 2, 3, 4, 5);
	table.masks[kCreateDepthStencilSurface] = ArgBits(0, 1, 2, 3, 4, 5);
	table.masks[kStretchRect] = ArgBits(4);
	table.masks[kCreateOffscreenPlainSurface] = ArgBits(0, 1, 2, 3);
	table.masks[kSetRenderTarget] = ArgBits(0);
	table.masks[kClear] = ArgBits(2);
	table.masks[kSetTransform] = ArgBits(0);
	table.masks[kSetRenderState] = ArgBits(0, 1);
	table.masks[kSetTextureStageState] = ArgBits(0, 1, 2);
	table.masks[kSetSamplerState] = ArgBits(0, 1, 2);
	table.masks[kSetSoftwareVertexProcessing] = ArgBits(0);
	table.masks[kDrawPrimitive] = ArgBits(0);
	table.masks[kDrawIndexedPrimitive] = ArgBits(0);
	table.masks[kDrawPrimitiveUP] = ArgBits(0, 3);
	table.masks[kDrawIndexedPrimitiveUP] = ArgBits(0, 5, 7);
	table.masks[kSetFVF] = ArgBits(0);
	table.masks[kSetVertexShaderConstantF] = ArgBits(0, 2);
	table.masks[kSetStreamSource] = ArgBits(0, 3);
	table.masks[kSetStreamSourceFreq] = ArgBits(0, 1);
	table.masks[kSetPixelShaderConstantF] = ArgBits(0, 2);
	table.masks[kCreateQuery] = ArgBits(0);
	return table;
}

constexpr MaskTable kMasks = BuildMasks();

constexpr const char* kCallerNames[DeviceCensusTable::Caller_COUNT] = { "game", "d3dx", "mod", "other" };

bool InRange(const DeviceCensusTable::Range& range, uintptr_t address)
{
	return address >= range.start && address < range.end;
}

void Mask(int method, const uint32_t* args, uint32_t* key)
{
	const uint32_t mask = DeviceCensusTable::ArgMask(method);

	for (int i = 0; i < DeviceCensusTable::kMaxKeyArgs; ++i)
		key[i] = (mask & (1u << i)) != 0 ? args[i] : 0;
}

uint32_t Hash(int method, Caller caller, const uint32_t* key)
{
	uint32_t hash = static_cast<uint32_t>(method) * 31u + static_cast<uint32_t>(caller);

	for (int i = 0; i < DeviceCensusTable::kMaxKeyArgs; ++i)
		hash = (hash ^ key[i]) * kHashMultiplier;

	return hash;
}

double PerFrame(LONG count, LONG frames)
{
	return static_cast<double>(count) / static_cast<double>(frames > 0 ? frames : 1);
}

void AppendLine(std::string& out, const char* text)
{
	out += text;
	out += '\n';
}

std::string JoinMasked(int method, const uint32_t* args)
{
	const uint32_t mask = DeviceCensusTable::ArgMask(method);
	std::string joined;

	for (int i = 0; i < DeviceCensusTable::kMaxKeyArgs; ++i)
	{
		if ((mask & (1u << i)) == 0)
			continue;

		if (!joined.empty())
			joined += ',';

		joined += std::to_string(args[i]);
	}

	return joined;
}

}

DeviceCensusTable::Caller DeviceCensusTable::Classify(const CallerRanges& ranges, uintptr_t returnAddress)
{
	if (InRange(ranges.game, returnAddress))
		return Caller_Game;

	if (InRange(ranges.d3dx, returnAddress))
		return Caller_D3dx;

	if (InRange(ranges.mod, returnAddress))
		return Caller_Mod;

	return Caller_Other;
}

uint32_t DeviceCensusTable::ArgMask(int method)
{
	if (method < 0 || method >= DeviceMethods::kCount)
		return 0;

	return kMasks.masks[method];
}

void DeviceCensusTable::Table::Reset()
{
	AcquireSRWLockExclusive(&m_valueLock);

	memset(m_scenes, 0, sizeof(m_scenes));
	memset(const_cast<LONG*>(m_frames), 0, sizeof(m_frames));
	memset(const_cast<LONG*>(&m_counts[0][0][0]), 0, sizeof(m_counts));
	memset(m_values, 0, sizeof(m_values));
	m_sceneCount = 0;
	m_currentSlot = 0;
	m_valueCount = 0;
	m_valuesDropped = 0;

	ReleaseSRWLockExclusive(&m_valueLock);
}

int DeviceCensusTable::Table::SceneSlot(uint32_t scene)
{
	const LONG used = m_sceneCount;

	for (LONG i = 0; i < used; ++i)
	{
		if (m_scenes[i] == scene)
			return i;
	}

	if (used >= kOverflowSlot)
		return kOverflowSlot;

	m_scenes[used] = scene;
	InterlockedExchange(&m_sceneCount, used + 1);
	return used;
}

void DeviceCensusTable::Table::EnterScene(uint32_t scene)
{
	InterlockedExchange(&m_currentSlot, SceneSlot(scene));
}

void DeviceCensusTable::Table::CountFrame()
{
	InterlockedIncrement(&m_frames[m_currentSlot]);
}

void DeviceCensusTable::Table::Count(int method, Caller caller)
{
	if (method < 0 || method >= DeviceMethods::kCount)
		return;

	InterlockedIncrement(&m_counts[m_currentSlot][caller][method]);
}

DeviceCensusTable::Table::Value* DeviceCensusTable::Table::FindOrAdd(int method, Caller caller, const uint32_t* key)
{
	uint32_t index = Hash(method, caller, key) & kValueTableMask;

	for (int probe = 0; probe < kMaxValues; ++probe, index = (index + 1) & kValueTableMask)
	{
		Value& value = m_values[index];

		if (value.hits == 0)
		{
			if (m_valueCount >= kMaxValues)
				return nullptr;

			value.method = method;
			value.caller = caller;
			memcpy(value.args, key, sizeof(value.args));
			++m_valueCount;
			return &value;
		}

		if (value.method == method && value.caller == caller && memcmp(value.args, key, sizeof(value.args)) == 0)
			return &value;
	}

	return nullptr;
}

void DeviceCensusTable::Table::CountValue(int method, Caller caller, const uint32_t* args)
{
	if (ArgMask(method) == 0)
		return;

	uint32_t key[kMaxKeyArgs] = {};
	Mask(method, args, key);

	AcquireSRWLockExclusive(&m_valueLock);
	Value* const value = FindOrAdd(method, caller, key);

	if (value != nullptr)
		++value->hits;
	else
		++m_valuesDropped;

	ReleaseSRWLockExclusive(&m_valueLock);
}

void DeviceCensusTable::Table::AppendScene(std::string& out, int slot) const
{
	const LONG frames = m_frames[slot];
	char line[160] = {};

	if (slot == kOverflowSlot)
		sprintf_s(line, "other scenes: %ld frames", frames);
	else
		sprintf_s(line, "scene %u: %ld frames", m_scenes[slot], frames);

	AppendLine(out, line);

	for (int caller = 0; caller < Caller_COUNT; ++caller)
	{
		std::vector<int> methods;

		for (int method = 0; method < DeviceMethods::kCount; ++method)
		{
			if (m_counts[slot][caller][method] > 0)
				methods.push_back(method);
		}

		std::sort(methods.begin(), methods.end(), [&](int left, int right) {
			return m_counts[slot][caller][left] > m_counts[slot][caller][right];
		});

		for (int method : methods)
		{
			const LONG count = m_counts[slot][caller][method];
			sprintf_s(line, "  %s %s %ld (%.2f/frame)", kCallerNames[caller], DeviceMethods::Name(method), count,
				PerFrame(count, frames));
			AppendLine(out, line);
		}
	}
}

void DeviceCensusTable::Table::AppendValues(std::string& out) const
{
	std::vector<Value> values;

	AcquireSRWLockShared(&m_valueLock);

	for (const Value& value : m_values)
	{
		if (value.hits > 0)
			values.push_back(value);
	}

	const LONG dropped = m_valuesDropped;
	ReleaseSRWLockShared(&m_valueLock);

	std::sort(values.begin(), values.end(), [](const Value& left, const Value& right) {
		if (left.method != right.method)
			return left.method < right.method;

		if (left.caller != right.caller)
			return left.caller < right.caller;

		return left.hits > right.hits;
	});

	char line[192] = {};

	for (const Value& value : values)
	{
		sprintf_s(line, "value %s %s %s x%ld", kCallerNames[value.caller], DeviceMethods::Name(value.method),
			JoinMasked(value.method, value.args).c_str(), value.hits);
		AppendLine(out, line);
	}

	sprintf_s(line, "values dropped %ld", dropped);
	AppendLine(out, line);
}

std::string DeviceCensusTable::Table::Report() const
{
	std::string out;
	const LONG scenes = m_sceneCount;

	for (LONG slot = 0; slot < scenes; ++slot)
		AppendScene(out, slot);

	if (m_frames[kOverflowSlot] > 0)
		AppendScene(out, kOverflowSlot);

	AppendValues(out);
	return out;
}
