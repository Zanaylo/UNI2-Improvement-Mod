#pragma once

#include "Core/BackgroundJob.h"
#include "Core/Formats/DdsImage.h"

#include <imgui.h>

#include <map>
#include <memory>
#include <string>

struct IDirect3DTexture9;

class StageThumbnails
{
public:
	StageThumbnails();
	~StageThumbnails();

	void BeginFrame();
	void Release();

	bool Draw(ImDrawList* draw, int key, int slot, int id, bool yours, bool replaced,
		const ImVec2& corner, const ImVec2& size, bool fitWhole = false);

private:
	enum class State
	{
		Unknown,
		Decoding,
		Ready,
		Missing,
	};

	struct Entry
	{
		State state = State::Unknown;
		IDirect3DTexture9* texture = nullptr;
		int width = 0;
		int height = 0;
	};

	struct Decoded
	{
		int key = -1;
		int slot = -1;
		int id = -1;
		bool yours = false;
		bool replaced = false;
		DdsImage::Image image;
		bool ok = false;
	};

	void TakeDecoded();
	void StartDecoding(int key, int slot, int id, bool yours, bool replaced);

	std::map<int, Entry> m_entries;
	std::shared_ptr<Decoded> m_decoded;
	BackgroundJob m_job;
	int m_uploads = 0;
	bool m_decoding = false;
};
