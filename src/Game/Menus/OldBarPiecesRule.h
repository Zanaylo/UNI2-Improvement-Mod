#pragma once

namespace OldBarPiecesRule
{
	struct Piece
	{
		int texture;
		int x;
		int y;
		int u;
		int v;
		int width;
		int height;

		bool operator==(const Piece& other) const
		{
			return texture == other.texture && x == other.x && y == other.y && u == other.u && v == other.v &&
				width == other.width && height == other.height;
		}
	};

	constexpr int kFrameTexture = 0;
	constexpr int kScreenMiddle = 640;

	constexpr int kMarkTop = 0x80;
	constexpr int kMarkWidth = 8;
	constexpr int kMarkHeight = 0x20;
	constexpr int kOldMarkLeft = 8;
	constexpr int kOldMarkWidth = 16;

	constexpr int kPointLeft = 0x180;
	constexpr int kPointTop = 0xd0;
	constexpr int kPointShiftLeftSide = -10;
	constexpr int kPointShiftRightSide = 8;
	constexpr int kPointDrop = 11;

	constexpr int kRoundTop = 0x1d8;
	constexpr int kRoundStep = 20;
	constexpr int kRoundFirstLeftSide = 490;
	constexpr int kRoundFirstRightSide = 766;
	constexpr int kOldRoundStep = 28;
	constexpr int kOldRoundFirstLeftSide = 487;
	constexpr int kOldRoundFirstRightSide = 767;
	constexpr int kRoundDrop = 12;

	constexpr int kClauseHeight = 16;
	constexpr int kClauseDrop = 6;
	constexpr int kClauseNumberTop = 0x130;
	constexpr int kClauseEndingTop = 0xc0;
	constexpr int kFinalClauseTop = 0xb0;
	constexpr int kClauseNumberX = 600;
	constexpr int kClauseEndingX = 610;
	constexpr int kClauseWordX = 626;
	constexpr int kFinalClauseX = 583;
	constexpr int kOldClauseNumberX = 592;
	constexpr int kOldClauseEndingX = 604;

	constexpr int kTimerTop = 0xd0;
	constexpr int kTimerHeight = 40;
	constexpr int kDigitWidth = 32;
	constexpr int kEndlessLeft = 0x140;
	constexpr int kOldDigitSize = 48;
	constexpr int kOldDigitTop = 320;
	constexpr int kOldEndlessLeft = 0;
	constexpr int kOldEndlessTop = 256;
	constexpr int kFirstDigitShift = -12;
	constexpr int kSecondDigitShift = -4;
	constexpr int kSecondDigitFrom = 620;
	constexpr int kTimerRaise = 2;

	// Eltnum's bullets: UNI2 draws them at y 96, UNI1 at y 114, below its lower rounds.
	constexpr int kBulletDrop = 18;

	inline Piece PlaceMark(Piece piece)
	{
		piece.x -= (kOldMarkWidth - kMarkWidth) / 2;
		piece.u = kOldMarkLeft;
		piece.width = kOldMarkWidth;
		return piece;
	}

	inline Piece PlacePoint(Piece piece)
	{
		piece.x += piece.x < kScreenMiddle ? kPointShiftLeftSide : kPointShiftRightSide;
		piece.y += kPointDrop;
		return piece;
	}

	inline Piece PlaceRound(Piece piece)
	{
		const bool leftSide = piece.x < kScreenMiddle;
		const int first = leftSide ? kRoundFirstLeftSide : kRoundFirstRightSide;
		const int oldFirst = leftSide ? kOldRoundFirstLeftSide : kOldRoundFirstRightSide;

		piece.x = oldFirst + (piece.x - first) / kRoundStep * kOldRoundStep;
		piece.y += kRoundDrop;
		return piece;
	}

	inline bool IsClause(const Piece& piece)
	{
		if (piece.height != kClauseHeight)
			return false;

		return (piece.v == kClauseNumberTop && (piece.x == kClauseNumberX || piece.x == kClauseWordX)) ||
			(piece.v == kClauseEndingTop && piece.x == kClauseEndingX) ||
			(piece.v == kFinalClauseTop && piece.x == kFinalClauseX);
	}

	inline Piece PlaceClause(Piece piece)
	{
		piece.y += kClauseDrop;

		if (piece.x == kClauseNumberX)
			piece.x = kOldClauseNumberX;
		else if (piece.x == kClauseEndingX)
			piece.x = kOldClauseEndingX;

		return piece;
	}

	inline Piece PlaceTimer(Piece piece)
	{
		piece.y -= kTimerRaise;
		piece.height = kOldDigitSize;

		if (piece.u == kEndlessLeft)
		{
			piece.u = kOldEndlessLeft;
			piece.v = kOldEndlessTop;
			return piece;
		}

		piece.x += piece.x < kSecondDigitFrom ? kFirstDigitShift : kSecondDigitShift;
		piece.u = piece.u / kDigitWidth * kOldDigitSize;
		piece.v = kOldDigitTop;
		piece.width = kOldDigitSize;
		return piece;
	}

	inline int PlaceBullets(int offsetY)
	{
		return offsetY + kBulletDrop;
	}

	inline Piece Place(const Piece& piece)
	{
		if (piece.texture != kFrameTexture)
			return piece;

		if (piece.v == kMarkTop && piece.width == kMarkWidth && piece.height == kMarkHeight)
			return PlaceMark(piece);

		if (piece.v == kPointTop && piece.u == kPointLeft)
			return PlacePoint(piece);

		if (piece.v == kTimerTop && piece.height == kTimerHeight)
			return PlaceTimer(piece);

		if (IsClause(piece))
			return PlaceClause(piece);

		return piece.v == kRoundTop ? PlaceRound(piece) : piece;
	}
}
