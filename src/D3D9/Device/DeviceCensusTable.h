#pragma once

#include "D3D9/Device/DeviceMethods.h"

#include <Windows.h>

#include <cstdint>
#include <string>

namespace DeviceCensusTable
{
	enum Caller
	{
		Caller_Game,
		Caller_D3dx,
		Caller_Mod,
		Caller_Other,
		Caller_COUNT
	};

	struct Range
	{
		uintptr_t start;
		uintptr_t end;
	};

	struct CallerRanges
	{
		Range game;
		Range d3dx;
		Range mod;
	};

	constexpr int kMaxScenes = 32;
	constexpr int kMaxValues = 4096;
	constexpr int kMaxKeyArgs = 8;

	Caller Classify(const CallerRanges& ranges, uintptr_t returnAddress);
	uint32_t ArgMask(int method);

	class Table
	{
	public:
		void Reset();

		void EnterScene(uint32_t scene);
		void CountFrame();
		void Count(int method, Caller caller);
		void CountValue(int method, Caller caller, const uint32_t* args);

		std::string Report() const;

	private:
		struct Value
		{
			LONG hits;
			int method;
			Caller caller;
			uint32_t args[kMaxKeyArgs];
		};

		int SceneSlot(uint32_t scene);
		Value* FindOrAdd(int method, Caller caller, const uint32_t* key);
		void AppendScene(std::string& out, int slot) const;
		void AppendValues(std::string& out) const;

		uint32_t m_scenes[kMaxScenes] = {};
		volatile LONG m_frames[kMaxScenes] = {};
		volatile LONG m_counts[kMaxScenes][Caller_COUNT][DeviceMethods::kCount] = {};
		volatile LONG m_sceneCount = 0;
		volatile LONG m_currentSlot = 0;

		Value m_values[kMaxValues] = {};
		LONG m_valueCount = 0;
		volatile LONG m_valuesDropped = 0;
		mutable SRWLOCK m_valueLock = SRWLOCK_INIT;
	};
}
