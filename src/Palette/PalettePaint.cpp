#include "Palette/PalettePaint.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/MemoryMap.h"
#include "Game/Engine/SceneWatch.h"
#include "Palette/EffectPaint.h"
#include "Palette/PaletteControl.h"
#include "Palette/PaletteMemory.h"
#include "Palette/PaletteMirror.h"
#include "Palette/PaletteSeat.h"
#include "Palette/PaletteTexture.h"
#include "Palette/PlayerSides.h"
#include "Training/FrameStepper.h"

#include <cstring>

namespace {

struct Player
{
	uint8_t colours[PalettePaint::kBytes];
	bool staged;

	uint8_t preview[PalettePaint::kBytes];
	bool previewing;

	uint8_t remote[PalettePaint::kBytes];
	bool hasRemote;

	uint8_t select[PalettePaint::kBytes];
	bool hasSelect;
	int selectChara;

	uint8_t companion[PalettePaint::kBytes];
	uint8_t previewCompanion[PalettePaint::kBytes];
	bool hasCompanion;

	uint32_t rows;

	uintptr_t owner;
	uintptr_t texture;

	int index;
	int indices[PaletteSeat::kCandidates];
	int count;
	uint32_t painted[PaletteSeat::kCandidates];

	uint8_t alpha[PaletteSeat::kCandidates][PalettePaint::kRows][PalettePaint::kColours];
	uint32_t haveAlpha[PaletteSeat::kCandidates];
	uint32_t reported[PaletteSeat::kCandidates];

	uint8_t lastNative[PaletteSeat::kCandidates][PalettePaint::kRows][PalettePaint::kBytes];

	int writes;
	bool painting;

	unsigned revision;
};

Player g_players[PalettePaint::kPlayers] = {};
unsigned g_pass = 0;
unsigned g_paintedPass = ~0u;
bool g_allowed = false;
bool g_atPreview = false;
bool g_hasWork = false;

unsigned g_changes = 0;
unsigned g_shownChanges = 0;

void NoteChange()
{
	++g_changes;
}

void RepaintIfChanged()
{
	const unsigned changes = g_changes + EffectPaint::GetChanges();

	if (changes == g_shownChanges)
		return;

	g_shownChanges = changes;
	FrameStepper::RequestRepaint();
}

uintptr_t ReadInner(uintptr_t named, int offset)
{
	uintptr_t inner = 0;

	if (!TryReadMemory(&inner, reinterpret_cast<const void*>(named + offset), sizeof(inner)))
		return 0;

	return inner;
}

int ResolveAt(uintptr_t named, int offset)
{
	return PaletteTexture::FindByPointer(ReadInner(named, offset));
}

int ResolveNamed(uintptr_t named)
{
	if (named < 0x10000 || (named & 3) != 0)
		return -1;

	const int known = PaletteTexture::FindByPointer(named);

	if (known >= 0)
		return known;

	uintptr_t vtable = 0;
	const uintptr_t dxTexVTable = RvaToAddress(GameOffsets::kDxTexVTable);

	if (dxTexVTable != 0 &&
		TryReadMemory(&vtable, reinterpret_cast<const void*>(named), sizeof(vtable)) &&
		vtable == dxTexVTable)
	{
		return ResolveAt(named, GameOffsets::kPaletteWrapperTexture);
	}

	return ResolveAt(named, GameOffsets::kPaletteWrapperTexture);
}

int ResolveNativeOverride(int player)
{
	if (g_atPreview)
		return -1;

	void* const chara = MemoryMap::GetCharaSlot(player);
	uint32_t table = 0;

	if (chara == nullptr || !MemoryMap::ReadStructDword(chara, GameOffsets::kPlayerDataPaletteTable, table) ||
		table == 0)
	{
		return -1;
	}

	uint32_t holder = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(table + GameOffsets::kPaletteTableOverride), holder) ||
		holder == 0)
	{
		return -1;
	}

	uint32_t wrapper = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(holder), wrapper) || wrapper == 0)
		return -1;

	return ResolveNamed(wrapper);
}

int ResolveOwners(int player, uintptr_t owner, int* out, int max)
{
	uintptr_t candidates[PaletteSeat::kCandidates] = {};
	const int count = PaletteSeat::GetCandidates(owner, candidates, PaletteSeat::kCandidates);

	int found = 0;

	for (int i = 0; i < count && found < max; ++i)
	{
		const int index = ResolveNamed(candidates[i]);

		if (index < 0)
			continue;

		bool seen = false;

		for (int slot = 0; slot < found; ++slot)
			seen = seen || out[slot] == index;

		if (!seen)
			out[found++] = index;
	}

	if (found == 0 && max > 0)
	{
		const int nativeIndex = ResolveNativeOverride(player);

		if (nativeIndex >= 0)
			out[found++] = nativeIndex;
	}

	return found;
}

bool IsPreviewScene(uint32_t scene)
{
	return scene == GameOffsets::kSceneCharaSelect || scene == GameOffsets::kSceneNetwork;
}

bool AnyPainted(const Player& entry)
{
	for (int slot = 0; slot < entry.count; ++slot)
	{
		if (entry.painted[slot] != 0)
			return true;
	}

	return false;
}

void NoticeUploads(Player& entry)
{
	for (int slot = 0; slot < entry.count; ++slot)
	{
		for (unsigned row = 0; row < PalettePaint::kRows; ++row)
		{
			const uint32_t bit = 1u << row;

			if ((entry.painted[slot] & bit) == 0)
				continue;

			uint8_t current[PalettePaint::kBytes] = {};

			if (!PaletteTexture::ReadRow(entry.indices[slot], row, current) ||
				memcmp(current, entry.lastNative[slot][row], PalettePaint::kBytes) == 0)
			{
				continue;
			}

			PaletteTexture::DropBackup(entry.indices[slot], row);
			entry.painted[slot] &= ~bit;
			entry.haveAlpha[slot] &= ~bit;
		}
	}
}

void Release(Player& entry)
{
	// In preview scenes the game can upload a new player's palette into a reused texture before
	// Release runs; drop stale backups first so Restore never overwrites the new player's colours.
	if (g_atPreview)
		NoticeUploads(entry);

	for (int slot = 0; slot < entry.count; ++slot)
	{
		for (unsigned row = 0; row < PalettePaint::kRows; ++row)
		{
			if ((entry.painted[slot] & (1u << row)) != 0)
				PaletteTexture::Restore(entry.indices[slot], row);
		}
	}

	memset(entry.painted, 0, sizeof(entry.painted));
	memset(entry.haveAlpha, 0, sizeof(entry.haveAlpha));
	memset(entry.reported, 0, sizeof(entry.reported));

	entry.count = 0;
	entry.index = -1;
	entry.texture = 0;
	entry.painting = false;
}

bool CacheAlpha(Player& entry, int slot, unsigned row)
{
	if ((entry.haveAlpha[slot] & (1u << row)) != 0)
		return true;

	uint8_t current[PalettePaint::kBytes] = {};

	if (!PaletteTexture::ReadRow(entry.indices[slot], row, current))
		return false;

	for (int i = 0; i < PalettePaint::kColours; ++i)
		entry.alpha[slot][row][i] = current[i * 4 + 3];

	entry.haveAlpha[slot] |= 1u << row;
	return true;
}

uint32_t RowsFor(const Player& entry, int player)
{
	if (g_atPreview)
		return 1u << player;

	return entry.rows != 0 ? entry.rows : 3u;
}

int CharaOf(int player)
{
	if (g_atPreview)
		return g_players[player].hasSelect ? g_players[player].selectChara : -1;

	return PaletteMemory::GetCharaNumber(player);
}

int GameRowOf(int player)
{
	if (g_atPreview)
		return player;

	const int side = PaletteSeat::GetSideByOwner(g_players[player].owner);

	return side >= 0 ? side : PlayerSides::ScreenSideOf(player);
}

void PaintSlot(Player& entry, int slot, const uint8_t* const (&sources)[PalettePaint::kRows], uint32_t drawn)
{
	uint8_t native[PalettePaint::kRows][PalettePaint::kBytes] = {};
	const uint8_t* ready[PalettePaint::kRows] = {};
	unsigned rows[PalettePaint::kRows] = {};
	int count = 0;

	for (unsigned row = 0; row < PalettePaint::kRows; ++row)
	{
		const uint8_t* const from = sources[row];

		if (from == nullptr || (drawn & (1u << row)) == 0)
			continue;

		const bool tell = (entry.reported[slot] & (1u << row)) == 0;

		if (tell)
			entry.reported[slot] |= 1u << row;

		if (!CacheAlpha(entry, slot, row))
		{
			if (tell)
				LOG_DEBUG("palette paint: texture %d row %u not read, nothing written",
					entry.indices[slot], row);

			continue;
		}

		uint8_t composed[PalettePaint::kBytes];

		for (int i = 0; i < PalettePaint::kColours; ++i)
		{
			composed[i * 4 + 0] = from[i * 4 + 2];
			composed[i * 4 + 1] = from[i * 4 + 1];
			composed[i * 4 + 2] = from[i * 4 + 0];
			composed[i * 4 + 3] = entry.alpha[slot][row][i];
		}

		const bool alreadyPainted = (entry.painted[slot] & (1u << row)) != 0;

		if (alreadyPainted && memcmp(composed, entry.lastNative[slot][row], PalettePaint::kBytes) == 0)
			continue;

		memcpy(native[count], composed, PalettePaint::kBytes);
		memcpy(entry.lastNative[slot][row], composed, PalettePaint::kBytes);

		if (tell)
			LOG_DEBUG("palette paint: texture %d row %u written", entry.indices[slot], row);

		ready[count] = native[count];
		rows[count] = row;
		++count;
	}

	if (count == 0)
		return;

	if (!PaletteTexture::WriteRowSet(entry.indices[slot], rows, ready, count))
		return;

	for (int i = 0; i < count; ++i)
		entry.painted[slot] |= 1u << rows[i];

	++entry.writes;
}

const uint8_t* SourceFor(const Player& entry)
{
	if (g_atPreview)
		return entry.hasSelect ? entry.select : nullptr;

	if (entry.previewing)
		return entry.preview;

	if (entry.hasRemote)
		return entry.remote;

	if (entry.staged)
		return entry.colours;

	return nullptr;
}

void LogLatch(int player, uintptr_t owner, uintptr_t was)
{
	LOG_DEBUG("palette latch: p%d takes owner 0x%08x, was 0x%08x  seat side %d  screen side %d", player,
		static_cast<unsigned>(owner), static_cast<unsigned>(was), PaletteSeat::GetSideByOwner(owner),
		PlayerSides::ScreenSideOf(player));
}

constexpr unsigned kMissingCheckPasses = 60;

struct MissingTexture
{
	uintptr_t owner;
	uintptr_t named;
	uintptr_t inner;
};

MissingTexture g_missingReported[PalettePaint::kPlayers] = {};

void ReportMissingTexture(int player, const Player& entry)
{
	MissingTexture& last = g_missingReported[player];

	if (entry.count > 0)
	{
		last = {};
		return;
	}

	if (g_atPreview || entry.owner == 0 || (g_pass % kMissingCheckPasses) != 0)
		return;

	uintptr_t candidates[PaletteSeat::kCandidates] = {};
	const int count = PaletteSeat::GetCandidates(entry.owner, candidates, PaletteSeat::kCandidates);
	const uintptr_t named = count > 0 ? candidates[0] : 0;
	const uintptr_t inner = named != 0 ? ReadInner(named, GameOffsets::kPaletteWrapperTexture) : 0;

	if (last.owner == entry.owner && last.named == named && last.inner == inner)
		return;

	last = { entry.owner, named, inner };

	LOG("palette missing: p%d owner 0x%08x, %d seat candidate(s), first 0x%08x (list %d) holds 0x%08x "
		"(list %d, rejected %d), list uses %d of %d slots",
		player, static_cast<unsigned>(entry.owner), count, static_cast<unsigned>(named),
		PaletteTexture::FindByPointer(named), static_cast<unsigned>(inner), PaletteTexture::FindByPointer(inner),
		PaletteTexture::WasRejected(inner) ? 1 : 0, PaletteTexture::GetSeenCount(), PaletteTexture::kMaxSeen);
}

uintptr_t OwnerFor(int player)
{
	if (g_atPreview)
		return PaletteSeat::GetOwner(player);

	void* const chara = MemoryMap::GetCharaSlot(player);
	uint32_t table = 0;

	if (chara == nullptr
		|| !MemoryMap::ReadStructDword(chara, GameOffsets::kPlayerDataPaletteTable, table))
	{
		return 0;
	}

	uint32_t owner = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(table + GameOffsets::kPaletteTableCurrent), owner))
		return 0;

	return PaletteSeat::GetSideByOwner(owner) >= 0 ? owner : 0;
}

void Follow(Player& entry, int player)
{
	const uintptr_t owner = OwnerFor(player);

	if (owner == 0)
	{
		if (g_atPreview && entry.owner != 0)
		{
			Release(entry);
			entry.owner = 0;
		}
		return;
	}

	if (owner == entry.owner)
		return;

	LogLatch(player, owner, entry.owner);
	Release(entry);
	entry.owner = owner;
}

}

void PalettePaint::Stage(int player, const uint8_t* colours)
{
	if (player < 0 || player >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[player];

	memcpy(entry.colours, colours, kBytes);
	entry.staged = true;
	++entry.revision;
	NoteChange();

	Follow(entry, player);
}

void PalettePaint::StageCompanion(int player, const uint8_t* colours)
{
	if (player < 0 || player >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[player];

	memcpy(entry.companion, colours, kBytes);
	entry.hasCompanion = true;
	++entry.revision;
	NoteChange();
}

static_assert(PalettePaint::HasDoppel(27), "Zohar summons the doppel");
static_assert(!PalettePaint::HasDoppel(2), "Waldstein has no doppel");
static_assert(!PalettePaint::HasDoppel(-1), "nobody has no doppel");

bool PalettePaint::HasCompanion(int player)
{
	return player >= 0 && player < kPlayers && g_players[player].hasCompanion;
}

void PalettePaint::PreviewCompanion(int player, const uint8_t* colours)
{
	if (player < 0 || player >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[player];

	if (memcmp(entry.previewCompanion, colours, kBytes) == 0)
		return;

	memcpy(entry.previewCompanion, colours, kBytes);
	NoteChange();
}

void PalettePaint::ClearCompanion(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].hasCompanion)
		return;

	g_players[player].hasCompanion = false;
	++g_players[player].revision;
	NoteChange();
}

bool PalettePaint::ReadCompanionColours(int player, uint8_t* rgba)
{
	if (player < 0 || player >= kPlayers || rgba == nullptr)
		return false;

	const int index = g_players[player].index;

	if (index < 0)
		return false;

	int side = PaletteSeat::GetSideByOwner(g_players[player].owner);

	if (side < 0)
		side = PlayerSides::ScreenSideOf(player);

	if (side < 0)
		return false;

	return PaletteTexture::ReadPristineRowAsRgba(index, static_cast<unsigned>(2 + side), rgba);
}

void PalettePaint::Clear(int player)
{
	if (player < 0 || player >= kPlayers)
		return;

	Player& entry = g_players[player];

	entry.staged = false;
	entry.previewing = false;
	entry.hasCompanion = false;
	++entry.revision;
	NoteChange();

	if (entry.hasRemote)
		return;

	Release(entry);

	entry.owner = 0;
}

void PalettePaint::StageRemote(int player, const uint8_t* colours)
{
	if (player < 0 || player >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[player];

	memcpy(entry.remote, colours, kBytes);
	entry.hasRemote = true;
	++entry.revision;
	NoteChange();

	Follow(entry, player);
}

void PalettePaint::ClearRemote(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].hasRemote)
		return;

	Player& entry = g_players[player];

	entry.hasRemote = false;
	++entry.revision;
	NoteChange();

	if (!entry.staged && !entry.previewing)
	{
		Release(entry);
		entry.owner = 0;
	}
}

bool PalettePaint::HasRemote(int player)
{
	return player >= 0 && player < kPlayers && g_players[player].hasRemote;
}

const uint8_t* PalettePaint::GetRemote(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].hasRemote)
		return nullptr;

	return g_players[player].remote;
}

void PalettePaint::StageSelect(int side, int chara, const uint8_t* colours)
{
	if (side < 0 || side >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[side];

	memcpy(entry.select, colours, kBytes);
	entry.hasSelect = true;
	entry.selectChara = chara;
	NoteChange();
}

void PalettePaint::ClearSelect(int side)
{
	if (side < 0 || side >= kPlayers || !g_players[side].hasSelect)
		return;

	g_players[side].hasSelect = false;
	NoteChange();
}

bool PalettePaint::IsStaged(int player)
{
	return player >= 0 && player < kPlayers && g_players[player].staged;
}

void PalettePaint::Preview(int player, const uint8_t* colours)
{
	if (player < 0 || player >= kPlayers || colours == nullptr)
		return;

	Player& entry = g_players[player];

	if (!entry.previewing || memcmp(entry.preview, colours, kBytes) != 0)
		NoteChange();

	memcpy(entry.preview, colours, kBytes);
	entry.previewing = true;

	Follow(entry, player);
}

void PalettePaint::EndPreview(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].previewing)
		return;

	Player& entry = g_players[player];

	entry.previewing = false;
	NoteChange();

	if (!entry.staged && !entry.hasRemote)
	{
		Release(entry);
		entry.owner = 0;
	}
}

void PalettePaint::OnFrame()
{
	++g_pass;
	RepaintIfChanged();

	static bool wasInMatch = false;
	const bool inMatch = GameState::IsInMatch();

	if (wasInMatch != inMatch)
	{
		wasInMatch = inMatch;
		EffectPaint::Forget();
	}

	const uint32_t scene = SceneWatch::Current();
	g_atPreview = IsPreviewScene(scene);
	g_allowed = g_atPreview || inMatch || g_modVals.paletteOutOfMatch;

	if (!g_allowed)
	{
		g_hasWork = false;

		for (int player = 0; player < kPlayers; ++player)
			Release(g_players[player]);

		return;
	}

	const bool checkUploads = scene == GameOffsets::kSceneNetwork;
	bool anyWork = false;

	for (int player = 0; player < kPlayers; ++player)
	{
		Player& entry = g_players[player];

		if (checkUploads)
			NoticeUploads(entry);

		Follow(entry, player);

		uintptr_t named = 0;
		uint32_t rows = 0;

		PaletteSeat::GetByOwner(entry.owner, named, rows);

		if (rows != 0)
			entry.rows = rows;

		int found[PaletteSeat::kCandidates] = {};
		const int count = ResolveOwners(player, entry.owner, found, PaletteSeat::kCandidates);

		for (int slot = 0; slot < count; ++slot)
			PaletteTexture::NoteInUse(found[slot]);

		const int index = count > 0 ? found[0] : -1;
		const uintptr_t resolved = PaletteTexture::GetSeen(index);

		bool same = count == entry.count && entry.texture == resolved;

		for (int slot = 0; slot < count && same; ++slot)
			same = entry.indices[slot] == found[slot];

		if (!same)
		{
			LOG_DEBUG("palette paint: p%d owner 0x%08x names %d texture(s) %d %d %d %d, was %d", player,
				static_cast<unsigned>(entry.owner), count,
				count > 0 ? found[0] : -1, count > 1 ? found[1] : -1,
				count > 2 ? found[2] : -1, count > 3 ? found[3] : -1, entry.index);

			Release(entry);
		}

		if (SourceFor(entry) == nullptr && AnyPainted(entry))
			Release(entry);

		for (int slot = 0; slot < count; ++slot)
			entry.indices[slot] = found[slot];

		entry.count = count;
		entry.index = index;
		entry.texture = resolved;
		entry.painting = index >= 0 && AnyPainted(entry);

		ReportMissingTexture(player, entry);

		if ((entry.count > 0 && SourceFor(entry) != nullptr) || AnyPainted(entry))
			anyWork = true;
	}

	g_hasWork = anyWork;
}

bool PalettePaint::ReadGameColours(int player, uint8_t* rgba)
{
	if (player < 0 || player >= kPlayers || rgba == nullptr)
		return false;

	const int index = g_players[player].index;
	const int row = GameRowOf(player);

	if (index < 0 || row < 0)
		return false;

	return PaletteTexture::ReadPristineRowAsRgba(index, static_cast<unsigned>(row), rgba);
}

bool PalettePaint::ReadWornColours(int player, uint8_t* rgba)
{
	if (!ReadGameColours(player, rgba))
		return false;

	if (!g_atPreview && PaletteMirror::IsMirroredRow(static_cast<unsigned>(GameRowOf(player))))
		PaletteMirror::Unmirror(CharaOf(player), rgba);

	return true;
}

void PalettePaint::OnDraw()
{
	if (!g_allowed || !g_hasWork)
		return;

	if (g_paintedPass == g_pass)
		return;

	g_paintedPass = g_pass;

	for (int player = 0; player < kPlayers; ++player)
	{
		Player& entry = g_players[player];

		if (!PaletteControl::CanWear(player))
		{
			if (AnyPainted(entry))
				Release(entry);

			continue;
		}

		const uint8_t* const source = entry.count > 0 ? SourceFor(entry) : nullptr;

		if (source == nullptr)
			continue;

		const uint8_t* companion = nullptr;

		if (entry.hasCompanion && !g_atPreview)
			companion = entry.previewing ? entry.previewCompanion : entry.companion;

		uint8_t facingLeft[kBytes];
		const uint8_t* const sources[kRows] = {
			source, PaletteMirror::FacingLeft(CharaOf(player), source, facingLeft), companion, companion };
		const uint32_t rows = RowsFor(entry, player);

		for (int slot = 0; slot < entry.count; ++slot)
			PaintSlot(entry, slot, sources, rows);
	}
}

bool PalettePaint::IsAtPreview()
{
	return g_atPreview;
}

bool PalettePaint::HasAnyWork()
{
	return g_hasWork;
}

bool PalettePaint::IsPainting(int player)
{
	return player >= 0 && player < kPlayers && g_players[player].painting
		&& AnyPainted(g_players[player]);
}

const uint8_t* PalettePaint::GetStaged(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].staged)
		return nullptr;

	return g_players[player].colours;
}

const uint8_t* PalettePaint::GetWearing(int player)
{
	if (player < 0 || player >= kPlayers)
		return nullptr;

	const Player& entry = g_players[player];

	if (entry.hasRemote)
		return entry.remote;

	return entry.staged ? entry.colours : nullptr;
}

const uint8_t* PalettePaint::GetStagedCompanion(int player)
{
	if (player < 0 || player >= kPlayers || !g_players[player].hasCompanion)
		return nullptr;

	return g_players[player].companion;
}

unsigned PalettePaint::GetRevision(int player)
{
	return player >= 0 && player < kPlayers ? g_players[player].revision : 0;
}

int PalettePaint::GetWrites(int player)
{
	return player >= 0 && player < kPlayers ? g_players[player].writes : 0;
}

int PalettePaint::GetIndex(int player)
{
	return player >= 0 && player < kPlayers ? g_players[player].index : -1;
}

uintptr_t PalettePaint::GetOwner(int player)
{
	return player >= 0 && player < kPlayers ? g_players[player].owner : 0;
}

int PalettePaint::GetInnerOffset()
{
	return GameOffsets::kPaletteWrapperTexture;
}
