#pragma once

#include <cstdint>

namespace FrameList
{
	struct WorldStep
	{
		float x;
		float y;
		float z;
	};

	struct FighterStep
	{
		bool present;
		float positionX;
		float positionY;
		float stepX;
		float stepY;
	};

	struct TickMotion
	{
		FighterStep fighters[2];
		bool freezeSide[2];
		bool freezeAll;
		bool freezeCamera;
	};

	class WorldTags
	{
	public:
		static constexpr int kMostTags = 1024;
		static constexpr int kSides = 2;
		static constexpr int kMatrixFloats = 16;
		static constexpr float kPixelX = 1.0f / 640.0f;
		static constexpr float kPixelY = 1.0f / 360.0f;

		WorldTags();
		void Add(const float* pushed, const float* objectWorld, uint64_t key, int side, bool shadow);
		void NoteView(const float* view);
		void Close(const FighterStep (&fighters)[kSides]);
		void Close(const TickMotion& motion);
		bool StepOfWorld(const float* transposed, WorldStep& step) const;
		bool StepOfView(const float* transposed, WorldStep& step) const;
		int Count() const { return Closed().count; }
		int ViewCount() const { return Closed().viewCount; }
		uint32_t Dropped() const { return m_dropped; }
		void Reset();

	private:
		static constexpr int kBuckets = 1024;
		static constexpr int16_t kNone = -1;

		struct Tag
		{
			float pushed[kMatrixFloats];
			float position[3];
			uint64_t key;
			int side;
			bool shadow;
			WorldStep step;
			int16_t nextInBucket;
		};

		struct Tick
		{
			Tag tags[kMostTags];
			int count;
			float view[kMatrixFloats];
			bool hasView;
			int viewCount;
			bool freezeCamera;
			int16_t buckets[kBuckets];
			int16_t objects[kMostTags];
			int objectCount;
		};

		static constexpr int kTicks = 3;

		static void Clear(Tick& tick);
		static int BucketOf(const float* pushed);
		static const Tag* FindPushed(const Tick& tick, const float* pushed, int bucket);
		static bool IsSameObject(const Tag& a, const Tag& b);
		static void SortObjects(Tick& tick);
		static const Tag* Nearest(const Tick& tick, const Tag& tag);
		static WorldStep StepOf(const Tag& tag, const Tick& previous, const TickMotion& motion);

		Tick& Open() { return m_ticks[m_open]; }
		const Tick& Closed() const { return m_ticks[(m_open + kTicks - 1) % kTicks]; }
		const Tick& Previous() const { return m_ticks[(m_open + kTicks - 2) % kTicks]; }

		Tick m_ticks[kTicks];
		int m_open = 0;
		uint32_t m_dropped = 0;
	};
}
