#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <Windows.h>

namespace CompactReplay
{
	constexpr char kMagic[4] = { 'U', '2', 'C', 'R' };
	constexpr uint8_t kFormatVersion = 1;

	struct UnpackOptions
	{
		uint32_t stage = 1;
		uint32_t bgm = 1;
		uint32_t color[2] = { 0, 1 };
		uint64_t steamId[2] = { 0, 0 };
		uint64_t author = 0;
		int32_t winner = -1;
		SYSTEMTIME time = {};
	};

	struct Info
	{
		uint8_t formatVersion = 0;
		uint16_t recordVersion = 0;
		uint8_t chara[2] = { 0, 0 };
		uint8_t roundCount = 0;
		uint32_t totalFrames = 0;
		uint32_t inputEvents[2] = { 0, 0 };
	};

	bool IsCompact(const uint8_t* bytes, size_t size);

	bool PackFromPayload(const uint8_t* payload, size_t payloadSize, uint16_t recordVersion,
		std::vector<uint8_t>& outCompact, std::string* outError = nullptr);

	bool PackFromRecord(const uint8_t* record, size_t recordSize,
		std::vector<uint8_t>& outCompact, std::string* outError = nullptr);

	bool UnpackToPayload(const uint8_t* compact, size_t compactSize, const UnpackOptions& options,
		std::vector<uint8_t>& outPayload, uint16_t* outRecordVersion = nullptr,
		std::string* outError = nullptr);

	bool UnpackToRecord(const uint8_t* compact, size_t compactSize, const UnpackOptions& options,
		std::vector<uint8_t>& outRecord, std::string* outError = nullptr);

	bool Inspect(const uint8_t* compact, size_t compactSize, Info& outInfo,
		std::string* outError = nullptr);
}
