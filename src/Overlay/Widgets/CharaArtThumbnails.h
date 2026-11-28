#pragma once

#include "Core/BackgroundJob.h"
#include "Core/Formats/DdsImage.h"

#include <imgui.h>

#include <map>
#include <memory>
#include <utility>

struct IDirect3DTexture9;

class CharaArtThumbnails
{
public:
	CharaArtThumbnails();
	~CharaArtThumbnails();

	void BeginFrame();
	void Release();

	bool Draw(ImDrawList* draw, int owner, const ImVec2& corner, const ImVec2& size, bool faceLeft = false);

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
		int owner = -1;
		bool faceLeft = false;
		DdsImage::Image image;
		bool ok = false;
	};

	using Key = std::pair<int, bool>;

	void TakeDecoded();
	void StartDecoding(int owner, bool faceLeft);

	std::map<Key, Entry> m_entries;
	std::shared_ptr<Decoded> m_decoded;
	BackgroundJob m_job;
	int m_uploads = 0;
	bool m_decoding = false;
};
