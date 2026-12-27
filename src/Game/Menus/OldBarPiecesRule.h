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

	inline Piece Place(const Piece& piece)
	{
		if (piece.texture != kFrameTexture)
			return piece;

		if (piece.v == kMarkTop && piece.width == kMarkWidth && piece.height == kMarkHeight)
			return PlaceMark(piece);

		if (piece.v == kPointTop && piece.u == kPointLeft)
			return PlacePoint(piece);

		return piece.v == kRoundTop ? PlaceRound(piece) : piece;
	}
}
