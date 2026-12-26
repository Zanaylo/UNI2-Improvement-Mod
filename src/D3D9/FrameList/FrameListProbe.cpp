#include "D3D9/FrameList/FrameListProbe.h"

#include "Core/CodeFingerprint.h"
#include "Core/MeasuredCode.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Draw/DrawQueue.h"
#include "D3D9/FrameList/EffectMatrices.h"
#include "D3D9/FrameList/FighterPrediction.h"
#include "D3D9/FrameList/FramePairing.h"
#include "D3D9/FrameList/PredictionError.h"
#include "D3D9/FrameList/ScreenProjection.h"
#include "D3D9/FrameList/WorldTags.h"
#include "Game/Battle/ScreenShake.h"
#include "Game/Engine/Camera.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/PlayerState.h"
#include "Game/Engine/SceneWatch.h"
#include "Hooks/GameHook.h"
#include "Palette/PaletteOwnerProbe.h"
#include "Training/Meter/SuperFlash.h"

#include <Windows.h>

#include <cfloat>
#include <intrin.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

using FrameList::FramePairing;
using FrameList::Kind;
using FrameList::KindCounts;
using FrameList::PredictionError;
using FrameList::ScreenPoint;
using FrameList::ScreenRect;
using FrameList::TickCounts;
using FrameListProbe::Outline;

constexpr uint8_t kScreenQuadType = 1;
constexpr uint8_t kWorldQuadType = 2;
constexpr size_t kTypeOffset = 0x08;
constexpr size_t kCornersOffset = 0x0c;
constexpr size_t kScreenCornerStride = 0x20;
constexpr size_t kWorldCornerStride = 0x1c;
constexpr int kCorners = 4;
constexpr uint32_t kNoSlot = 0xff;
constexpr uint32_t kTicksPerLine = 60;
constexpr float kQueueWidth = 1280.0f;
constexpr float kQueueHeight = 720.0f;
constexpr float kOutlineMargin = 64.0f;
constexpr float kCameraStill = 0.5f;
constexpr float kQueueTo1080 = 1080.0f / kQueueHeight;
constexpr int kSides = 2;
constexpr float kSubpixels = 128.0f;
constexpr float kFighterTo1080 = kQueueTo1080 / kSubpixels;
constexpr int kSamplesToPredict = 2;
constexpr int kSamplesForSteadyStep = 3;
constexpr int kFighterWords = 0x400 / sizeof(uint32_t);
constexpr int kWordsPerLine = 64;
constexpr int kMostOutlines = 1024;
constexpr int kMostViews = 8;
constexpr size_t kObjectSide = 0x64;
constexpr size_t kObjectPass = 0x68;
constexpr uint32_t kShadowPass = 0x80000000u;
constexpr float kQueueHalfWidth = kQueueWidth * 0.5f;
constexpr float kQueueHalfHeight = kQueueHeight * 0.5f;
constexpr size_t kObjectWorld = 0x74;
constexpr size_t kObjectView = 0x78;
constexpr size_t kObjectProjection = 0x7c;
constexpr size_t kObjectBank = 0x80;
constexpr size_t kObjectOwner = 0x88;
constexpr int kPartDefinition = 1;
constexpr float kIdentity[EffectMatrices::kFloats] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

const CodeFingerprint kDrawHubCode[] = {
	{ GameOffsets::kFnHan6DrawObject, { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68 }, 6, GameOffsets::kHan6DrawObjectUnwind,
		{ 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00 }, 6 },
	{ GameOffsets::kFnHan6DrawLayer, { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xC8, 0x00, 0x00, 0x00, 0xA1 }, 10,
		GameOffsets::kSecurityCookie, { 0x33, 0xC5 }, 2 },
	{ GameOffsets::kFnHan6DrawPart, { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68 }, 6, GameOffsets::kHan6DrawPartUnwind,
		{ 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00 }, 6 },
};

using DrawObjectFn = void(__fastcall*)(void* walker, void* unused, void* object);
using DrawLayerFn = void(__fastcall*)(void* walker, void* unused, uint32_t mode, uint32_t sub, uint32_t slot);
using DrawPartFn = void(__fastcall*)(const uint32_t* part);

GameHook<DrawObjectFn> g_objectHook("Han6 draw object");
GameHook<DrawLayerFn> g_layerHook("Han6 draw layer");
GameHook<DrawPartFn> g_partHook("Han6 draw part");

struct Window
{
	TickCounts counts;
	ScreenRect bounds[FrameList::Kind_Count];
	uint32_t ticks;
	uint32_t objects;
	uint32_t unprojected;
	uint32_t cameraMoves;
	float cameraMost;
	uint32_t viewsMost;
	PredictionError errors{ kQueueTo1080 };
	PredictionError camera{ kQueueTo1080 };
	PredictionError fighterLinear{ kFighterTo1080 };
	PredictionError fighterSimulation{ kFighterTo1080 };
};

struct FighterTrack
{
	FrameList::FighterSample earlier;
	FrameList::FighterSample before;
	FrameList::FighterSample now;
	int samples;
};

struct Placed
{
	ScreenPoint corners[kCorners];
	ScreenPoint anchor;
};

struct DrawnObject
{
	uint64_t identity;
	int side;
	bool shadow;
	const void* worldAddress;
	float world[EffectMatrices::kFloats];
	float view[EffectMatrices::kFloats];
	float projection[EffectMatrices::kFloats];
	bool placed;
	bool active;
};

struct TickViews
{
	float views[kMostViews][EffectMatrices::kFloats];
	float projection[EffectMatrices::kFloats];
	int count;
};

struct Outlines
{
	Outline items[kMostOutlines];
	int count;
};

FramePairing g_pairing;
FrameList::WorldTags g_tags;
Window g_line = {};
Window g_total = {};
Outlines g_outlines[2] = {};
int g_outlineWrite = 0;
DrawnObject g_drawn = {};
uint32_t g_slot = kNoSlot;
uint32_t g_part = 0;
int g_dumpTicks = 0;
bool g_dumped = false;
uint32_t g_objectsThisTick = 0;
TickViews g_views = {};
ScreenPoint g_camera = {};
ScreenPoint g_cameraBefore = {};
bool g_cameraSeen = false;
bool g_cameraHasBefore = false;
FighterTrack g_fighterTracks[kSides] = {};
uint32_t g_fighterFrame = 0;
SuperFlash g_superFlash;
bool g_freezeSide[kSides] = {};
bool g_freezeAll = false;
bool g_wasShaking = false;
DWORD g_presentThread = 0;
bool g_installed = false;
bool g_recording = false;
// Off in live play: pairing 4096 items of one key took 20 ms a tick, and each such tick stalled the online match.
bool g_measuring = false;
char g_status[96] = "not started";

uint64_t Mix(uint64_t value)
{
	value += 0x9e3779b97f4a7c15ull;
	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
	value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
	return value ^ (value >> 31);
}

uint64_t Pair(uint32_t high, uint32_t low)
{
	return (static_cast<uint64_t>(high) << 32) | low;
}

uint64_t KeyOf(uint64_t who, uint64_t detail, uint32_t layer, uint8_t type)
{
	return Mix(who ^ Mix(detail) ^ ((static_cast<uint64_t>(layer) << 8) | type));
}

bool ReadField(const uint8_t* object, size_t field, uint32_t& value)
{
	return TryReadMemory(&value, object + field, sizeof(value));
}

bool ReadMatrix(const uint8_t* object, size_t field, float (&matrix)[EffectMatrices::kFloats])
{
	const void* address = nullptr;

	return TryReadMemory(&address, object + field, sizeof(address)) && address != nullptr &&
		TryReadMemory(matrix, address, sizeof(matrix));
}

DrawnObject ReadObject(const uint8_t* object, uint32_t caller)
{
	DrawnObject drawn = {};
	uint32_t side = 0;
	uint32_t pass = 0;
	uint32_t bank = 0;
	uint32_t owner = 0;

	ReadField(object, kObjectSide, side);
	ReadField(object, kObjectPass, pass);
	ReadField(object, kObjectBank, bank);
	ReadField(object, kObjectOwner, owner);

	drawn.identity = Mix(Pair(caller, side)) ^ Pair(bank, owner);
	drawn.side = static_cast<int>(side);
	drawn.shadow = (pass & kShadowPass) != 0;
	TryReadMemory(&drawn.worldAddress, object + kObjectWorld, sizeof(drawn.worldAddress));
	drawn.placed = ReadMatrix(object, kObjectWorld, drawn.world) && ReadMatrix(object, kObjectView, drawn.view) &&
		ReadMatrix(object, kObjectProjection, drawn.projection);
	drawn.active = true;
	return drawn;
}

void NoteView(const DrawnObject& drawn)
{
	if (!drawn.placed)
		return;

	for (int view = 0; view < g_views.count; ++view)
	{
		if (memcmp(g_views.views[view], drawn.view, sizeof(drawn.view)) == 0)
			return;
	}

	if (g_views.count >= kMostViews)
		return;

	if (g_views.count == 0)
		memcpy(g_views.projection, drawn.projection, sizeof(drawn.projection));


	memcpy(g_views.views[g_views.count++], drawn.view, sizeof(drawn.view));
}

bool ObjectAnchor(ScreenPoint& anchor)
{
	if (!g_drawn.active || !g_drawn.placed)
		return false;

	const float* const chain[] = { g_drawn.world, g_drawn.view, g_drawn.projection };
	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	return FrameList::ProjectThrough(chain, 3, origin, kQueueWidth, kQueueHeight, anchor);
}

Kind KindOf(uint8_t type)
{
	if (type == kWorldQuadType)
		return PaletteOwnerProbe::CurrentDrawObject() != nullptr ? FrameList::Kind_Chara : FrameList::Kind_World;

	return type == kScreenQuadType ? FrameList::Kind_Screen : FrameList::Kind_Other;
}

bool IsWorld(Kind kind)
{
	return kind == FrameList::Kind_World || kind == FrameList::Kind_Chara;
}

const float* CornerOf(const uint8_t* command, Kind kind, int corner)
{
	const size_t stride = kind == FrameList::Kind_Screen ? kScreenCornerStride : kWorldCornerStride;
	return reinterpret_cast<const float*>(command + kCornersOffset + corner * stride);
}

ScreenRect EmptyBounds()
{
	return { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
}

void ResetWindow(Window& window)
{
	window = Window();

	for (ScreenRect& bounds : window.bounds)
		bounds = EmptyBounds();
}

void Merge(ScreenRect& into, const ScreenRect& more)
{
	into.left = more.left < into.left ? more.left : into.left;
	into.top = more.top < into.top ? more.top : into.top;
	into.right = more.right > into.right ? more.right : into.right;
	into.bottom = more.bottom > into.bottom ? more.bottom : into.bottom;
}

ScreenPoint CentreOf(const ScreenRect& rect)
{
	return { (rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f };
}

bool Project(const float* point, ScreenPoint& out)
{
	const float* const chain[] = { EffectMatrices::World(), EffectMatrices::View(), EffectMatrices::Projection() };

	if (chain[0] == nullptr || chain[1] == nullptr || chain[2] == nullptr)
		return false;

	const float position[3] = { point[0], point[1], point[2] };
	return FrameList::ProjectThrough(chain, 3, position, kQueueWidth, kQueueHeight, out);
}

bool PlaceWorld(const uint8_t* command, Kind kind, Placed& placed)
{
	const float origin[3] = { 0.0f, 0.0f, 0.0f };

	for (int corner = 0; corner < kCorners; ++corner)
	{
		if (!Project(CornerOf(command, kind, corner), placed.corners[corner]))
			return false;
	}

	return Project(origin, placed.anchor);
}

void PlaceAsIs(const uint8_t* command, Kind kind, Placed& placed)
{
	for (int corner = 0; corner < kCorners; ++corner)
	{
		const float* point = CornerOf(command, kind, corner);
		placed.corners[corner] = { point[0], point[1] };
	}

	placed.anchor = CentreOf(FrameList::RectOf(placed.corners, kCorners));
}

bool FitsTheQueue(const ScreenRect& rect)
{
	return rect.left > -kOutlineMargin && rect.top > -kOutlineMargin && rect.right < kQueueWidth + kOutlineMargin &&
		rect.bottom < kQueueHeight + kOutlineMargin;
}

void KeepOutline(const ScreenRect& rect, Kind kind)
{
	Outlines& outlines = g_outlines[g_outlineWrite];

	if (outlines.count >= kMostOutlines || !FitsTheQueue(rect))
		return;

	outlines.items[outlines.count++] = { rect.left, rect.top, rect.right, rect.bottom, kind };
}

uint32_t CallerAbove()
{
	const uint32_t* frame = DrawQueue::PushFrame();
	uint32_t pair[2] = {};

	if (frame == nullptr || !TryReadMemory(pair, frame, sizeof(pair)))
		return 0;

	return pair[1];
}

uint32_t GameRva(uint32_t address)
{
	const uint32_t base = static_cast<uint32_t>(GetGameBaseAddress());
	return address > base ? address - base : 0;
}

void DumpItem(uint32_t layer, const uint8_t* command, uint8_t type, Kind kind, const Placed& placed, bool projected)
{
	char text[640] = {};
	int used = sprintf_s(text, "[FrameList] item layer %u type %u kind %d object %016llx slot %u part 0x%08x caller 0x%06x above 0x%06x local",
		layer, type, kind, g_drawn.active ? g_drawn.identity : 0ull, g_slot, g_part, GameRva(DrawQueue::PushCaller()),
		GameRva(CallerAbove()));

	for (int corner = 0; corner < kCorners && kind != FrameList::Kind_Other; ++corner)
	{
		const float* point = CornerOf(command, kind, corner);
		used += sprintf_s(text + used, sizeof(text) - used, " (%.1f %.1f %.1f)", point[0], point[1], point[2]);
	}

	if (g_drawn.active && g_drawn.placed)
		used += sprintf_s(text + used, sizeof(text) - used, " world %p t (%.3f %.3f %.3f)", g_drawn.worldAddress, g_drawn.world[12],
			g_drawn.world[13], g_drawn.world[14]);

	if (projected)
	{
		const ScreenRect rect = FrameList::RectOf(placed.corners, kCorners);
		sprintf_s(text + used, sizeof(text) - used, " screen %.0f..%.0f %.0f..%.0f anchor (%.1f %.1f)", rect.left,
			rect.right, rect.top, rect.bottom, placed.anchor.x, placed.anchor.y);
	}

	LOG("%s", text);
	g_dumped = true;
}

class Recorder : public DrawQueue::IObserver
{
public:
	uint32_t OnPush(uint32_t layer, void* command) override
	{
		if (!g_recording || GetCurrentThreadId() != g_presentThread)
			return layer;

		const uint8_t* bytes = static_cast<const uint8_t*>(command);
		const uint8_t type = bytes[kTypeOffset];
		const Kind kind = KindOf(type);
		const bool owned = g_drawn.active;
		if (!g_measuring && !(owned && IsWorld(kind)))
			return layer;

		const uint64_t key = owned ? KeyOf(g_drawn.identity, g_slot, layer, type)
			: KeyOf(Pair(DrawQueue::PushCaller(), CallerAbove()), 0, layer, type);

		Placed placed = {};
		const bool projected = IsWorld(kind) && PlaceWorld(bytes, kind, placed);
		if (projected && owned)
			g_tags.Add(EffectMatrices::World(), g_drawn.world, key, g_drawn.side, g_drawn.shadow);

		if (g_measuring)
			MeasureItem(layer, bytes, type, kind, owned, key, placed, projected);

		return layer;
	}

private:
	static void MeasureItem(uint32_t layer, const uint8_t* bytes, uint8_t type, Kind kind, bool owned, uint64_t key,
		Placed& placed, bool projected)
	{
		if (!projected && kind != FrameList::Kind_Other)
			PlaceAsIs(bytes, kind, placed);

		if (projected)
			ObjectAnchor(placed.anchor);

		g_line.unprojected += IsWorld(kind) && !projected ? 1 : 0;

		if (kind != FrameList::Kind_Other)
		{
			const ScreenRect rect = FrameList::RectOf(placed.corners, kCorners);
			Merge(g_line.bounds[kind], rect);
			KeepOutline(rect, kind);
		}

		g_pairing.Add(key, owned, kind, placed.anchor.x, placed.anchor.y);

		if (g_dumpTicks > 0)
			DumpItem(layer, bytes, type, kind, placed, projected);
	}
};

Recorder g_recorder;

void __fastcall HookedDrawObject(void* walker, void* unused, void* object)
{
	const DrawnObject outer = g_drawn;
	g_drawn = ReadObject(static_cast<const uint8_t*>(object), GameRva(reinterpret_cast<uint32_t>(_ReturnAddress())));
	if (g_measuring)
		NoteView(g_drawn);

	if (g_drawn.placed)
		g_tags.NoteView(g_drawn.view);
	++g_objectsThisTick;
	g_objectHook.Original()(walker, unused, object);
	g_drawn = outer;
}

void __fastcall HookedDrawLayer(void* walker, void* unused, uint32_t mode, uint32_t sub, uint32_t slot)
{
	const uint32_t outer = g_slot;
	g_slot = slot;
	g_layerHook.Original()(walker, unused, mode, sub, slot);
	g_slot = outer;
}

void __fastcall HookedDrawPart(const uint32_t* part)
{
	const uint32_t outer = g_part;
	g_part = part == nullptr ? 0 : part[kPartDefinition];
	g_partHook.Original()(part);
	g_part = outer;
}

bool Install()
{
	if (g_installed)
		return true;

	const int mismatch = MeasuredCode::FirstMismatch(kDrawHubCode);
	if (mismatch != MeasuredCode::kAllMatch)
	{
		sprintf_s(g_status, "rva 0x%x is not the measured 1.43 code", static_cast<unsigned>(kDrawHubCode[mismatch].siteRva));
		return false;
	}

	if (!EffectMatrices::Install(g_status, sizeof(g_status)))
		return false;

	if (!DrawQueue::Install() || !DrawQueue::AddObserver(&g_recorder))
	{
		sprintf_s(g_status, "the draw queue hook is not available");
		return false;
	}

	if (!g_objectHook.CreateRva(GameOffsets::kFnHan6DrawObject, &HookedDrawObject) ||
		!g_layerHook.CreateRva(GameOffsets::kFnHan6DrawLayer, &HookedDrawLayer) ||
		!g_partHook.CreateRva(GameOffsets::kFnHan6DrawPart, &HookedDrawPart))
	{
		sprintf_s(g_status, "the draw hub hooks failed");
		return false;
	}

	g_installed = true;
	return true;
}

void SetHooksEnabled(bool enabled)
{
	DrawQueue::Want(DrawQueue::User_FrameList, enabled);
	EffectMatrices::SetEnabled(enabled);
	g_objectHook.SetEnabled(enabled);
	g_layerHook.SetEnabled(enabled);
	g_partHook.SetEnabled(enabled);
}

void Add(KindCounts& into, const KindCounts& more)
{
	into.items += more.items;
	into.owned += more.owned;
	into.paired += more.paired;
	into.jumps += more.jumps;
}

void Add(Window& into, const Window& more)
{
	for (int kind = 0; kind < FrameList::Kind_Count; ++kind)
	{
		Add(into.counts.kinds[kind], more.counts.kinds[kind]);
		Merge(into.bounds[kind], more.bounds[kind]);
	}

	into.counts.dropped += more.counts.dropped;
	into.ticks += more.ticks;
	into.objects += more.objects;
	into.unprojected += more.unprojected;
	into.cameraMoves += more.cameraMoves;
	into.cameraMost = more.cameraMost > into.cameraMost ? more.cameraMost : into.cameraMost;
	into.viewsMost = more.viewsMost > into.viewsMost ? more.viewsMost : into.viewsMost;
	into.errors.Merge(more.errors);
	into.camera.Merge(more.camera);
	into.fighterLinear.Merge(more.fighterLinear);
	into.fighterSimulation.Merge(more.fighterSimulation);
}

double PerTick(uint32_t value, uint32_t ticks)
{
	return ticks == 0 ? 0.0 : static_cast<double>(value) / ticks;
}

double Percent(uint32_t part, uint32_t whole)
{
	return whole == 0 ? 0.0 : 100.0 * part / whole;
}

int DescribeErrors(const PredictionError::KindErrors& errors, char* text, size_t capacity)
{
	if (errors.count == 0)
		return 0;

	const uint32_t underOne = errors.buckets[0] + errors.buckets[1];
	return sprintf_s(text, capacity,
		" predicted %u mean %.2f worst %.1f under 1 px %.1f%% (1080p px <0.5/<1/<2/<4/<8/more %u/%u/%u/%u/%u/%u)",
		errors.count, errors.sum / errors.count, errors.worst, Percent(underOne, errors.count), errors.buckets[0],
		errors.buckets[1], errors.buckets[2], errors.buckets[3], errors.buckets[4], errors.buckets[5]);
}

std::string Describe(const Window& window)
{
	static const char* const kNames[FrameList::Kind_Count] = { "world", "chara", "screen", "other" };
	char text[2400] = {};
	int used = sprintf_s(text, "%u ticks, %.1f objects/tick, dropped %u, unprojected %u, camera moved %u ticks (most %.1f px), views/tick up to %u",
		window.ticks, PerTick(window.objects, window.ticks), window.counts.dropped, window.unprojected,
		window.cameraMoves, window.cameraMost, window.viewsMost);

	for (int kind = 0; kind < FrameList::Kind_Count; ++kind)
	{
		const KindCounts& counts = window.counts.kinds[kind];
		used += sprintf_s(text + used, sizeof(text) - used, " | %s %.1f/tick owned %.1f%% paired %.1f%% jumps %.2f%%",
			kNames[kind], PerTick(counts.items, window.ticks), Percent(counts.owned, counts.items),
			Percent(counts.paired, counts.items), Percent(counts.jumps, counts.paired));
		used += DescribeErrors(window.errors.Of(static_cast<Kind>(kind)), text + used, sizeof(text) - used);

		const ScreenRect& bounds = window.bounds[kind];
		if (bounds.left > bounds.right)
			continue;

		used += sprintf_s(text + used, sizeof(text) - used, " x %.0f..%.0f y %.0f..%.0f", bounds.left, bounds.right,
			bounds.top, bounds.bottom);
	}

	used += sprintf_s(text + used, sizeof(text) - used, " | camera");
	used += DescribeErrors(window.camera.Of(FrameList::Kind_World), text + used, sizeof(text) - used);
	used += sprintf_s(text + used, sizeof(text) - used, " | fighters linear");
	used += DescribeErrors(window.fighterLinear.Of(FrameList::Kind_Chara), text + used, sizeof(text) - used);
	used += sprintf_s(text + used, sizeof(text) - used, " | fighters simulation");
	DescribeErrors(window.fighterSimulation.Of(FrameList::Kind_Chara), text + used, sizeof(text) - used);
	return text;
}

void TrackCamera()
{
	const float* const chain[] = { kIdentity, g_views.views[0], g_views.projection };
	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	const uint32_t views = static_cast<uint32_t>(g_views.count);
	ScreenPoint camera = {};

	g_line.viewsMost = views > g_line.viewsMost ? views : g_line.viewsMost;
	g_views.count = 0;

	if (views == 0 || !FrameList::ProjectThrough(chain, 3, origin, kQueueWidth, kQueueHeight, camera))
	{
		g_cameraSeen = false;
		g_cameraHasBefore = false;
		return;
	}

	if (g_cameraSeen && g_cameraHasBefore)
		g_line.camera.OnMotion({ FrameList::Kind_World, g_cameraBefore, g_camera, camera });

	const float moved = std::fabs(camera.x - g_camera.x) + std::fabs(camera.y - g_camera.y);
	const bool counted = g_cameraSeen && moved > kCameraStill;
	g_line.cameraMoves += counted ? 1 : 0;
	g_line.cameraMost = counted && moved > g_line.cameraMost ? moved : g_line.cameraMost;
	g_cameraBefore = g_camera;
	g_cameraHasBefore = g_cameraSeen;
	g_camera = camera;
	g_cameraSeen = true;
}

uint32_t GameFrame()
{
	uint32_t frame = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFrameCounterA)), frame);
	return frame;
}

bool ReadFighter(void* fighter, FrameList::FighterSample& sample)
{
	int x = 0;
	int y = 0;
	uint32_t speedY = 0;
	uint32_t secondSpeedY = 0;
	int16_t hitstop = 0;
	if (!Camera::GetWorldPosition(fighter, x, y) || !MemoryMap::ReadStructDword(fighter, GameOffsets::kPlayerDataSpeedY, speedY) ||
		!MemoryMap::ReadStructDword(fighter, GameOffsets::kPlayerDataSecondSpeedY, secondSpeedY) ||
		!TryReadMemory(&hitstop, static_cast<const uint8_t*>(fighter) + GameOffsets::kPlayerDataHitstop, sizeof(hitstop)))
	{
		return false;
	}

	sample = { x, y, static_cast<int32_t>(speedY) + static_cast<int32_t>(secondSpeedY), hitstop };
	return true;
}

ScreenPoint PointOf(const FrameList::FighterPoint& point)
{
	return { static_cast<float>(point.x), static_cast<float>(point.y) };
}

void ScoreFighter(FighterTrack& track, const FrameList::FighterSample& sample)
{
	if (g_measuring && track.samples >= kSamplesToPredict)
	{
		const ScreenPoint actual = PointOf({ sample.x, sample.y });
		g_line.fighterLinear.AddError(FrameList::Kind_Chara, PointOf(FrameList::PredictLinear(track.before, track.now)), actual);
		g_line.fighterSimulation.AddError(FrameList::Kind_Chara, PointOf(FrameList::PredictFromSimulation(track.before, track.now)),
			actual);
	}

	track.earlier = track.before;
	track.before = track.now;
	track.now = sample;
	++track.samples;
}

bool TrackFighters()
{
	const uint32_t frame = GameFrame();
	if (frame == g_fighterFrame)
		return false;

	const bool consecutive = frame == g_fighterFrame + 1;
	if (!consecutive)
		g_superFlash.Reset();

	g_fighterFrame = frame;

	void* fighters[kSides] = {};
	const int count = MemoryMap::EnumerateCharaSlots(fighters, kSides, true);
	PlayerState::State states[kSides] = {};
	bool valid[kSides] = {};

	for (int side = 0; side < kSides; ++side)
	{
		FighterTrack& track = g_fighterTracks[side];
		FrameList::FighterSample sample = {};
		track.samples = consecutive ? track.samples : 0;
		if (side >= count || !ReadFighter(fighters[side], sample))
		{
			track.samples = 0;
			continue;
		}

		ScoreFighter(track, sample);
		valid[side] = true;
		TryReadMemory(states[side].moveCodeEx,
			static_cast<const uint8_t*>(fighters[side]) + GameOffsets::kPlayerDataMoveCodeEx,
			sizeof(states[side].moveCodeEx));
		MemoryMap::ReadStructDword(fighters[side], GameOffsets::kPlayerDataMvCountFrame, states[side].mvCountFrame);
	}

	g_superFlash.Update(states, valid, kSides, { false, false });

	const bool flashFreezing = g_superFlash.IsFreezing();
	bool anyEnemyStop = false;
	for (int side = 0; side < kSides; ++side)
	{
		if (valid[side] && (states[side].moveCodeEx[2] & GameOffsets::kMoveCode2EnemyAntenStop) != 0)
			anyEnemyStop = true;
	}

	for (int side = 0; side < kSides; ++side)
	{
		const bool hitstop = valid[side] && g_fighterTracks[side].now.hitstop > 1;
		const bool stoppedByFlash = flashFreezing &&
			(!anyEnemyStop || (valid[side] && (states[side].moveCodeEx[2] & GameOffsets::kMoveCode2EnemyAntenStop) != 0));
		g_freezeSide[side] = hitstop || stoppedByFlash;
	}

	g_freezeAll = (valid[0] && valid[1] && g_freezeSide[0] && g_freezeSide[1]) || (flashFreezing && !anyEnemyStop);
	return true;
}

FrameList::FighterStep StepOf(const FighterTrack& track, bool advancing)
{
	if (track.samples < 1)
		return {};

	const FrameList::FighterPoint next = advancing && track.samples >= kSamplesForSteadyStep ?
		FrameList::PredictSteady(track.earlier, track.before, track.now) : FrameList::FighterPoint{ track.now.x, track.now.y };
	const float toWorldX = 1.0f / (kSubpixels * kQueueHalfWidth);
	const float toWorldY = -1.0f / (kSubpixels * kQueueHalfHeight);
	return { true, track.now.x * toWorldX, track.now.y * toWorldY, (next.x - track.now.x) * toWorldX, (next.y - track.now.y) * toWorldY };
}

void CloseTags(bool advancing)
{
	const bool shaking = ScreenShake::IsShaking();
	const bool freezeCamera = shaking || g_wasShaking;
	g_wasShaking = shaking;

	FrameList::TickMotion motion = {};
	motion.fighters[0] = StepOf(g_fighterTracks[0], advancing);
	motion.fighters[1] = StepOf(g_fighterTracks[1], advancing);
	motion.freezeSide[0] = g_freezeSide[0];
	motion.freezeSide[1] = g_freezeSide[1];
	motion.freezeAll = g_freezeAll;
	motion.freezeCamera = freezeCamera;
	g_tags.Close(motion);
}

void SwapOutlines()
{
	g_outlineWrite ^= 1;
	g_outlines[g_outlineWrite].count = 0;
}

void CloseMeasures()
{
	const TickCounts counts = g_pairing.Close(&g_line.errors);

	for (int kind = 0; kind < FrameList::Kind_Count; ++kind)
		Add(g_line.counts.kinds[kind], counts.kinds[kind]);

	g_line.counts.dropped += counts.dropped;
	g_line.objects += g_objectsThisTick;
	++g_line.ticks;
	g_objectsThisTick = 0;
	TrackCamera();
	SwapOutlines();

	if (g_line.ticks < kTicksPerLine)
		return;

	LOG_DEBUG("[FrameList] scene %u: %s", SceneWatch::Current(), Describe(g_line).c_str());
	Add(g_total, g_line);
	ResetWindow(g_line);
}

void CloseTick()
{
	CloseTags(TrackFighters());
	if (g_measuring)
		CloseMeasures();
}

void LogFighterWords(int side, const void* fighter)
{
	uint32_t words[kFighterWords] = {};
	if (!TryReadMemory(words, fighter, sizeof(words)))
		return;

	for (int first = 0; first < kFighterWords; first += kWordsPerLine)
	{
		char text[kWordsPerLine * 9 + 64] = {};
		int used = sprintf_s(text, "[FrameList] fighter %d words 0x%x", side, static_cast<unsigned>(first * sizeof(uint32_t)));
		for (int word = first; word < first + kWordsPerLine; ++word)
			used += sprintf_s(text + used, sizeof(text) - used, " %x", words[word]);

		LOG("%s", text);
	}
}

void LogTickEnd()
{
	const uint32_t frame = GameFrame();

	void* fighters[kSides] = {};
	const int count = MemoryMap::EnumerateCharaSlots(fighters, kSides, true);
	float scale = 0.0f;
	int x[kSides] = {};
	int y[kSides] = {};
	for (int side = 0; side < count; ++side)
		Camera::GetWorldPosition(fighters[side], x[side], y[side]);

	Camera::GetPositionScale(scale);
	LOG("[FrameList] tick end frame %u camera (%.2f %.2f) fighters %d (%.2f %.2f) (%.2f %.2f) at %p %p", frame, g_camera.x, g_camera.y,
		count, x[0] * scale, y[0] * scale, x[1] * scale, y[1] * scale, fighters[0], fighters[1]);

	for (int side = 0; side < count; ++side)
		LogFighterWords(side, fighters[side]);
}

void ResetAll()
{
	g_pairing.Reset();
	g_tags.Reset();
	ResetWindow(g_line);
	ResetWindow(g_total);
	g_outlines[0].count = 0;
	g_outlines[1].count = 0;
	g_objectsThisTick = 0;
	g_cameraSeen = false;
	g_cameraHasBefore = false;
	for (FighterTrack& track : g_fighterTracks)
		track = FighterTrack();

	g_fighterFrame = 0;
	g_superFlash.Reset();
	g_freezeSide[0] = false;
	g_freezeSide[1] = false;
	g_freezeAll = false;
	g_wasShaking = false;
	g_views.count = 0;
	g_presentThread = 0;
	EffectMatrices::Forget();
}

}

bool FrameListProbe::Start()
{
	if (!Install())
		return false;

	ResetAll();
	g_recording = true;
	SetHooksEnabled(true);
	sprintf_s(g_status, "recording");
	return true;
}

void FrameListProbe::Stop()
{
	if (!g_installed)
		return;

	g_recording = false;
	g_measuring = false;
	SetHooksEnabled(false);
	g_outlines[0].count = 0;
	g_outlines[1].count = 0;
	sprintf_s(g_status, "stopped");
}

void FrameListProbe::Measure()
{
	if (g_measuring)
		return;

	g_pairing.Reset();
	g_objectsThisTick = 0;
	g_measuring = true;
}

std::string FrameListProbe::Report()
{
	Window total = g_total;
	Add(total, g_line);
	return std::string(g_status) + ": " + Describe(total);
}

bool FrameListProbe::Dump(int ticks)
{
	if (!g_recording)
		return false;

	Measure();
	g_dumpTicks = ticks;
	return true;
}

bool FrameListProbe::IsRecording()
{
	return g_recording;
}

const FrameList::WorldTags& FrameListProbe::Tags()
{
	return g_tags;
}

int FrameListProbe::LastOutlines(const Outline*& outlines)
{
	const Outlines& last = g_outlines[g_outlineWrite ^ 1];
	outlines = last.items;
	return last.count;
}

void FrameListProbe::OnFrame()
{
	if (!g_recording)
		return;

	if (g_presentThread == 0)
	{
		g_presentThread = GetCurrentThreadId();
		g_pairing.Reset();
		return;
	}

	CloseTick();
	if (g_dumped)
		LogTickEnd();

	g_dumpTicks -= g_dumped ? 1 : 0;
	g_dumped = false;
}
