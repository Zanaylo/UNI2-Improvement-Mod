#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace TrainingSetup
{
	enum class Scope : uint8_t
	{
		General = 0,
		Pair = 1,
	};

	constexpr int kRecordingSlots = 10;

	struct Setup
	{
		Scope scope = Scope::General;
		uint32_t blockVersion = 0;
		std::vector<uint8_t> block;
		std::vector<uint32_t> extras;
		int homeChara = -1;
		int dummyChara = -1;
		std::vector<uint32_t> pair;
		std::array<std::string, kRecordingSlots> recordings;
	};

	inline int RecordingCount(const Setup& setup)
	{
		int count = 0;

		for (const std::string& recording : setup.recordings)
			count += recording.empty() ? 0 : 1;

		return count;
	}
}
