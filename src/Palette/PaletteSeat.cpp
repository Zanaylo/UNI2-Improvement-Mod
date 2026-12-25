#include "Palette/PaletteSeat.h"

#include "Core/logger.h"
#include "Training/FrameStepper.h"
#include "Core/utils.h"

#include <cstring>

namespace {

constexpr int kStaleFrames = 120;
constexpr int kLiveFrames = 4;

PaletteSeat::Seat g_seats[PaletteSeat::kMaxSeats] = {};
int g_count = 0;
int g_frame = 0;

struct Candidate
{
	uintptr_t texture;
	int draws;
	int lastSeenFrame;
};

Candidate g_candidates[PaletteSeat::kMaxSeats][PaletteSeat::kCandidates] = {};

struct Flip
{
	int count;
	int first;
	int last;
};

constexpr int kFlipQuietFrames = 60;

Flip g_flips[PaletteSeat::kMaxSeats] = {};

bool IsLive(const PaletteSeat::Seat& seat)
{
	return seat.texture != 0 && g_frame - seat.lastSeenFrame <= kLiveFrames;
}

bool DrewSideLately(const PaletteSeat::Seat& seat, int side)
{
	return (seat.rows & (1u << side)) != 0 && g_frame - seat.lastSeenOnSide[side] <= kLiveFrames;
}

bool Serves(const PaletteSeat::Seat& seat, int side)
{
	return seat.side == side || DrewSideLately(seat, side);
}

const PaletteSeat::Seat* Busiest(int side, bool liveOnly)
{
	const PaletteSeat::Seat* best = nullptr;

	for (int i = 0; i < g_count; ++i)
	{
		const PaletteSeat::Seat& seat = g_seats[i];

		if (seat.texture == 0)
			continue;

		if (liveOnly ? !DrewSideLately(seat, side) : !Serves(seat, side))
			continue;

		if (liveOnly && !IsLive(seat))
			continue;

		if (best == nullptr ||
			seat.lastSeenOnSide[side] > best->lastSeenOnSide[side] ||
			(seat.lastSeenOnSide[side] == best->lastSeenOnSide[side] && seat.draws > best->draws))
		{
			best = &seat;
		}
	}

	return best;
}

const PaletteSeat::Seat* Occupant(int side)
{
	if (side < 0 || side >= PaletteSeat::kSides)
		return nullptr;

	return Busiest(side, true);
}

int FindSeat(uintptr_t owner)
{
	for (int i = 0; i < g_count; ++i)
	{
		if (g_seats[i].owner == owner)
			return i;
	}

	return -1;
}

bool IsLiveCandidate(const Candidate& candidate)
{
	return candidate.texture != 0 && g_frame - candidate.lastSeenFrame <= kLiveFrames;
}

void Take(Candidate& candidate, uintptr_t texture)
{
	candidate.texture = texture;
	candidate.draws = 1;
	candidate.lastSeenFrame = g_frame;
}

void Remember(int seat, uintptr_t texture)
{
	Candidate* const row = g_candidates[seat];

	for (int i = 0; i < PaletteSeat::kCandidates; ++i)
	{
		if (row[i].texture != texture)
			continue;

		++row[i].draws;
		row[i].lastSeenFrame = g_frame;
		return;
	}

	for (int i = 0; i < PaletteSeat::kCandidates; ++i)
	{
		if (IsLiveCandidate(row[i]))
			continue;

		Take(row[i], texture);
		return;
	}

	int weakest = 0;

	for (int i = 1; i < PaletteSeat::kCandidates; ++i)
	{
		if (row[i].draws < row[weakest].draws)
			weakest = i;
	}

	if (--row[weakest].draws <= 0)
		Take(row[weakest], texture);
}

bool Beats(const Candidate& candidate, const Candidate& other)
{
	const bool live = IsLiveCandidate(candidate);

	if (live != IsLiveCandidate(other))
		return live;

	return candidate.draws > other.draws;
}

int BestCandidate(int seat, const bool* taken)
{
	const Candidate* const row = g_candidates[seat];

	int best = -1;

	for (int i = 0; i < PaletteSeat::kCandidates; ++i)
	{
		if (row[i].texture == 0 || (taken != nullptr && taken[i]))
			continue;

		if (best < 0 || Beats(row[i], row[best]))
			best = i;
	}

	return best;
}

uintptr_t ChosenCandidate(int seat)
{
	const int best = BestCandidate(seat, nullptr);

	return best >= 0 ? g_candidates[seat][best].texture : 0;
}

void Drop(int index)
{
	for (int i = index; i < g_count - 1; ++i)
	{
		g_seats[i] = g_seats[i + 1];
		g_flips[i] = g_flips[i + 1];
		memcpy(g_candidates[i], g_candidates[i + 1], sizeof(g_candidates[i]));
	}

	--g_count;

	memset(&g_seats[g_count], 0, sizeof(g_seats[g_count]));
	memset(&g_flips[g_count], 0, sizeof(g_flips[g_count]));
	memset(g_candidates[g_count], 0, sizeof(g_candidates[g_count]));
}

void ReportFlips(int seat)
{
	Flip& flip = g_flips[seat];

	if (flip.count == 0 || g_frame - flip.last < kFlipQuietFrames)
		return;

	LOG_DEBUG("palette seat: owner 0x%08x changed side %d time(s) between frame %d and %d, and is now on "
		"side %d", static_cast<unsigned>(g_seats[seat].owner), flip.count, flip.first, flip.last,
		g_seats[seat].side);

	flip.count = 0;
}

}

void PaletteSeat::OnDraw(uintptr_t owner, uintptr_t texture, int row)
{
	if (owner == 0 || texture == 0 || row < 0)
		return;

	int seat = FindSeat(owner);

	if (seat < 0)
	{
		if (g_count >= kMaxSeats)
			return;

		seat = g_count++;

		memset(&g_seats[seat], 0, sizeof(g_seats[seat]));
		memset(&g_flips[seat], 0, sizeof(g_flips[seat]));
		memset(g_candidates[seat], 0, sizeof(g_candidates[seat]));

		g_seats[seat].owner = owner;
	}

	Seat& entry = g_seats[seat];

	const int side = row & 1;

	if (entry.draws > 0 && entry.side != side)
	{
		Flip& flip = g_flips[seat];

		if (flip.count == 0)
			flip.first = g_frame;

		++flip.count;
		flip.last = g_frame;
	}

	entry.side = side;
	entry.lastSeenOnSide[side] = g_frame;

	if (row < 32)
		entry.rows |= 1u << row;

	entry.lastSeenFrame = g_frame;
	++entry.draws;

	Remember(seat, texture);
	entry.texture = ChosenCandidate(seat);
}

void PaletteSeat::OnFrame()
{
	if (FrameStepper::NeedsFrozenFrameReplay())
		return;

	++g_frame;

	for (int i = g_count - 1; i >= 0; --i)
	{
		ReportFlips(i);

		if (g_frame - g_seats[i].lastSeenFrame > kStaleFrames)
			Drop(i);
	}
}

int PaletteSeat::GetSeatCount()
{
	return g_count;
}

bool PaletteSeat::GetSeat(int index, Seat& out)
{
	if (index < 0 || index >= g_count)
		return false;

	out = g_seats[index];
	return true;
}

uintptr_t PaletteSeat::GetTexture(int side)
{
	const Seat* const seat = Occupant(side);

	return seat != nullptr ? seat->texture : 0;
}

uint32_t PaletteSeat::GetRows(int side)
{
	const Seat* const seat = Occupant(side);

	return seat != nullptr ? seat->rows : 0;
}

uintptr_t PaletteSeat::GetOwner(int side)
{
	const Seat* const seat = Occupant(side);

	return seat != nullptr ? seat->owner : 0;
}

bool PaletteSeat::GetByOwner(uintptr_t owner, uintptr_t& outTexture, uint32_t& outRows)
{
	for (int i = 0; i < g_count; ++i)
	{
		if (g_seats[i].owner != owner || !IsLive(g_seats[i]))
			continue;

		outTexture = g_seats[i].texture;
		outRows = g_seats[i].rows;
		return true;
	}

	return false;
}

int PaletteSeat::GetCandidates(uintptr_t owner, uintptr_t* out, int max)
{
	if (owner == 0 || out == nullptr || max <= 0)
		return 0;

	const int seat = FindSeat(owner);

	if (seat < 0 || !IsLive(g_seats[seat]))
		return 0;

	bool taken[kCandidates] = {};
	int count = 0;

	while (count < max)
	{
		const int best = BestCandidate(seat, taken);

		if (best < 0)
			break;

		taken[best] = true;
		out[count++] = g_candidates[seat][best].texture;
	}

	return count;
}

int PaletteSeat::GetSideByOwner(uintptr_t owner)
{
	if (owner == 0)
		return -1;

	for (int i = 0; i < g_count; ++i)
	{
		if (g_seats[i].owner == owner)
			return g_seats[i].side;
	}

	return -1;
}

int PaletteSeat::GetFrame()
{
	return g_frame;
}

void PaletteSeat::Reset()
{
	g_count = 0;
	memset(g_seats, 0, sizeof(g_seats));
	memset(g_candidates, 0, sizeof(g_candidates));
}
