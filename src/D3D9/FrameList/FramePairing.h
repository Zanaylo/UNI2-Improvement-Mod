#pragma once

#include "D3D9/FrameList/ScreenProjection.h"

#include <cstdint>

namespace FrameList
{
	enum Kind : uint8_t
	{
		Kind_World,
		Kind_Chara,
		Kind_Screen,
		Kind_Other,
		Kind_Count
	};

	struct KindCounts
	{
		uint32_t items;
		uint32_t owned;
		uint32_t paired;
		uint32_t jumps;
	};

	struct TickCounts
	{
		KindCounts kinds[Kind_Count];
		uint32_t dropped;
	};

	struct Motion
	{
		Kind kind;
		ScreenPoint before;
		ScreenPoint now;
		ScreenPoint next;
	};

	class IMotionSink
	{
	public:
		virtual ~IMotionSink() = default;
		virtual void OnMotion(const Motion& motion) = 0;
	};

	class FramePairing
	{
	public:
		static constexpr int kMostItems = 4096;
		static constexpr float kJumpDistance = 32.0f;

		bool Add(uint64_t key, bool owned, Kind kind, float x, float y);
		TickCounts Close(IMotionSink* motions = nullptr);
		void Reset();

	private:
		struct Item
		{
			uint64_t key;
			uint32_t order;
			float x;
			float y;
			Kind kind;
			bool owned;
			bool taken;
			bool hasPrevious;
			ScreenPoint previous;
		};

		static void Sort(Item* items, int count);
		static int RunEnd(const Item* items, int start, int count, uint64_t key);
		void Pair(TickCounts& counts, IMotionSink* motions);
		static void PairRun(Item* current, int currentCount, Item* previous, int previousCount, TickCounts& counts,
			IMotionSink* motions);
		static void Follow(Item& item, const Item& before, IMotionSink* motions);

		Item m_ticks[2][kMostItems] = {};
		int m_counts[2] = {};
		int m_current = 0;
		uint32_t m_dropped = 0;
	};
}
