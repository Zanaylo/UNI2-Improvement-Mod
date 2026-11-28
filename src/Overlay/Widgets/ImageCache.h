#pragma once

#include "Core/BackgroundJob.h"
#include "Core/Formats/ImageDecode.h"

#include <imgui.h>

#include <mutex>
#include <string>
#include <vector>

struct IDirect3DTexture9;

class ImageCache
{
public:
	ImageCache();
	~ImageCache();

	int Request(const std::string& path, int maxSide);
	bool Get(int handle, ImTextureID& outTexture, int& outWidth, int& outHeight);
	bool Failed(int handle);
	void Reload(int handle);
	void Forget(int handle);

	void BeginFrame();
	void Release();

private:
	enum class State
	{
		Empty,
		Pending,
		Decoding,
		Decoded,
		Uploaded,
		Failed,
	};

	struct Entry
	{
		std::string path;
		int maxSide = 0;
		State state = State::Empty;
		ImageDecode::Image image;
		IDirect3DTexture9* texture = nullptr;
		int width = 0;
		int height = 0;
	};

	Entry* At(int handle);
	bool DecodePending();
	void Upload(Entry& entry);
	void Unload(Entry& entry);
	void DropTexture(Entry& entry);

	std::mutex m_lock;
	std::vector<Entry> m_entries;
	BackgroundJob m_job;
	int m_uploads = 0;
};
