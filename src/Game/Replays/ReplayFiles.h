#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <Windows.h>

namespace ReplayFiles
{
	constexpr size_t kRecordSize = 0x7a88;
	constexpr int kSlotCount = 400;

	struct Info
	{
		bool used = false;
		bool locked = false;
		int version = 0;
		int winner = -1;
		uint32_t payloadSize = 0;
		SYSTEMTIME time = {};
		int chara[2] = { -1, -1 };
		uint64_t steamId[2] = {};
		std::string title[2];
		std::string name[2];
	};

	bool IsAvailable();

	bool IsLive();

	int AccountCount();
	int SelectedAccount();
	bool IsSignedInAccount();
	std::string AccountLabel(int index);
	void SelectAccount(int index);

	bool ReadInfo(int slot, Info& out);
	void DescribeHeader(const uint8_t* header, Info& out);
	int CountUsed();

	std::string PlayerName(const Info& info, int player);

	std::string DescribeSlot(const Info& info);
	std::string FileNameFor(const Info& info, int matchNumber);

	std::string Export(int slot);
	std::string SaveRecord(const std::vector<uint8_t>& record, const std::string& note);
	std::string SaveRecord(const std::vector<uint8_t>& record, const std::string& note,
		const std::string names[2]);
	std::string WriteRecordFile(const std::vector<uint8_t>& record, const Info& info, const std::string& name);
	int ExportAll(std::string& outError);

	bool Import(const std::string& path, std::string& outError);

	bool RequestPlayback(const std::string& path, std::string& outError);
	std::string MatchupOf(const std::string& path);
	bool IsLoadingPatch();

	bool ReadRecordFile(const std::string& path, std::vector<uint8_t>& out, std::string outNames[2],
		std::string& outError);
	bool ReadFileInfo(const std::string& path, Info& out, uint64_t* outFileBytes = nullptr);
	bool CanPlay();

	bool Initialize();

	void OnGameFrame();

	bool IsPlaybackSession();

	int FindFreeSlot();

	int CurrentVersion();

	void SetAutoExport(bool enabled);
	bool GetAutoExport();

	void Update();

	const char* GetStatus();

	void ReadInputBlock(int& outCount, int& outLevel);
	bool ClearInputBlock();

	const char* DescribeInputState();

	std::string GetFolder();
	const std::vector<std::string>& ListFiles();
	int FilesRevision();

	void Refresh();
}
