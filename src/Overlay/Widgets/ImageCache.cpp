#include "Overlay/Widgets/ImageCache.h"

#include "Core/FileSystem.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/TextureGraveyard.h"

#include <d3d9.h>

#include <cstring>

namespace {

constexpr int kUploadsPerFrame = 2;
constexpr int kChannels = 4;

ImTextureID TextureId(IDirect3DTexture9* texture)
{
	return static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture));
}

IDirect3DTexture9* MakeTexture(const ImageDecode::Image& image)
{
	IDirect3DDevice9* const device = DeviceHooks::GetDevice();

	if (device == nullptr || image.width <= 0 || image.height <= 0)
		return nullptr;

	IDirect3DTexture9* texture = nullptr;

	if (FAILED(device->CreateTexture(image.width, image.height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
		&texture, nullptr)))
	{
		return nullptr;
	}

	D3DLOCKED_RECT locked = {};

	if (FAILED(texture->LockRect(0, &locked, nullptr, 0)))
	{
		texture->Release();
		return nullptr;
	}

	const size_t row = static_cast<size_t>(image.width) * kChannels;

	for (int y = 0; y < image.height; ++y)
	{
		memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
			image.pixels.data() + static_cast<size_t>(y) * row, row);
	}

	texture->UnlockRect(0);
	return texture;
}

}

ImageCache::ImageCache()
	: m_job("image cache")
{
}

ImageCache::~ImageCache()
{
	Release();
}

ImageCache::Entry* ImageCache::At(int handle)
{
	if (handle <= 0 || handle > static_cast<int>(m_entries.size()))
		return nullptr;

	Entry& entry = m_entries[static_cast<size_t>(handle - 1)];
	return entry.state == State::Empty ? nullptr : &entry;
}

int ImageCache::Request(const std::string& path, int maxSide)
{
	std::lock_guard<std::mutex> guard(m_lock);

	for (size_t i = 0; i < m_entries.size(); ++i)
	{
		const Entry& entry = m_entries[i];

		if (entry.state != State::Empty && entry.maxSide == maxSide && _stricmp(entry.path.c_str(), path.c_str()) == 0)
			return static_cast<int>(i) + 1;
	}

	Entry fresh;
	fresh.path = path;
	fresh.maxSide = maxSide;
	fresh.state = State::Pending;

	for (size_t i = 0; i < m_entries.size(); ++i)
	{
		if (m_entries[i].state != State::Empty)
			continue;

		m_entries[i] = fresh;
		return static_cast<int>(i) + 1;
	}

	m_entries.push_back(fresh);
	return static_cast<int>(m_entries.size());
}

bool ImageCache::Get(int handle, ImTextureID& outTexture, int& outWidth, int& outHeight)
{
	std::lock_guard<std::mutex> guard(m_lock);
	Entry* const entry = At(handle);

	if (entry == nullptr)
		return false;

	if (entry->state == State::Decoded && m_uploads < kUploadsPerFrame)
	{
		++m_uploads;
		Upload(*entry);
	}

	if (entry->state != State::Uploaded)
		return false;

	outTexture = TextureId(entry->texture);
	outWidth = entry->width;
	outHeight = entry->height;
	return true;
}

bool ImageCache::Failed(int handle)
{
	std::lock_guard<std::mutex> guard(m_lock);
	const Entry* const entry = At(handle);
	return entry == nullptr || entry->state == State::Failed;
}

void ImageCache::Reload(int handle)
{
	std::lock_guard<std::mutex> guard(m_lock);
	Entry* const entry = At(handle);

	if (entry == nullptr || entry->state == State::Decoding)
		return;

	Unload(*entry);
	entry->state = State::Pending;
}

void ImageCache::Forget(int handle)
{
	std::lock_guard<std::mutex> guard(m_lock);
	Entry* const entry = At(handle);

	if (entry == nullptr || entry->state == State::Decoding)
		return;

	Unload(*entry);
	*entry = Entry();
}

void ImageCache::BeginFrame()
{
	m_uploads = 0;

	if (m_job.IsBusy())
		return;

	bool pending = false;

	{
		std::lock_guard<std::mutex> guard(m_lock);

		for (const Entry& entry : m_entries)
			pending = pending || entry.state == State::Pending;
	}

	if (pending)
		m_job.Start([this]() { return DecodePending(); });
}

void ImageCache::Release()
{
	std::lock_guard<std::mutex> guard(m_lock);

	for (Entry& entry : m_entries)
	{
		if (entry.state != State::Uploaded)
			continue;

		DropTexture(entry);
		entry.state = entry.image.pixels.empty() ? State::Pending : State::Decoded;
	}
}

bool ImageCache::DecodePending()
{
	for (;;)
	{
		std::string path;
		int maxSide = 0;
		size_t index = 0;

		{
			std::lock_guard<std::mutex> guard(m_lock);

			for (index = 0; index < m_entries.size(); ++index)
			{
				if (m_entries[index].state == State::Pending)
					break;
			}

			if (index == m_entries.size())
				return true;

			m_entries[index].state = State::Decoding;
			path = m_entries[index].path;
			maxSide = m_entries[index].maxSide;
		}

		std::vector<uint8_t> blob;
		ImageDecode::Image image;
		const bool decoded = ReadWholeFile(path, blob) && ImageDecode::DecodeFitted(blob, maxSide, image);

		std::lock_guard<std::mutex> guard(m_lock);
		Entry& entry = m_entries[index];

		if (entry.state != State::Decoding)
			continue;

		entry.image = std::move(image);
		entry.state = decoded ? State::Decoded : State::Failed;
	}
}

void ImageCache::Upload(Entry& entry)
{
	entry.texture = MakeTexture(entry.image);

	if (entry.texture == nullptr)
	{
		entry.state = State::Failed;
		return;
	}

	entry.width = entry.image.width;
	entry.height = entry.image.height;
	entry.state = State::Uploaded;
}

void ImageCache::Unload(Entry& entry)
{
	DropTexture(entry);
	entry.image = ImageDecode::Image();
}

void ImageCache::DropTexture(Entry& entry)
{
	if (entry.texture != nullptr)
		TextureGraveyard::Bury(entry.texture);

	entry.texture = nullptr;
}
