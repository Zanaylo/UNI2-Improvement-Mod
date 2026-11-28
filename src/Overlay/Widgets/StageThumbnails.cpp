#include "Overlay/Widgets/StageThumbnails.h"

#include "Core/FileSystem.h"
#include "Core/Formats/ImageDecode.h"
#include "Core/Formats/ImageOps.h"
#include "Core/utils.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/TextureGraveyard.h"
#include "Game/Files/DataArchive.h"
#include "Game/Files/ModFiles.h"
#include "Game/Stages/BgListOverride.h"
#include "Game/Stages/StageLibrary.h"
#include "Game/Stages/StageThumb.h"

#include <d3d9.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr int kCardWidth = 120;
constexpr int kCardHeight = 320;
constexpr size_t kCardBytes = static_cast<size_t>(kCardWidth) * kCardHeight * 4;
constexpr int kSheetColumns = 8;
constexpr int kFirstX = 4;
constexpr int kFirstY = 2;
constexpr int kPitchX = 128;
constexpr int kPitchY = 336;
constexpr int kSecondSheet = 24;
constexpr int kUploadsPerFrame = 4;
constexpr int kChannels = 4;

std::mutex g_sheetLock;
DdsImage::Image g_sheets[2];
bool g_sheetTried[2] = {};

bool LoadPickerSheet(int sheetIndex, DdsImage::Image& out)
{
	if (sheetIndex < 0 || sheetIndex > 1)
		return false;

	std::lock_guard<std::mutex> guard(g_sheetLock);

	if (!g_sheetTried[sheetIndex])
	{
		g_sheetTried[sheetIndex] = true;
		const char* const file = sheetIndex == 0 ? "stage_thumb00.dds" : "stage_thumb01.dds";
		const char* const modKey = sheetIndex == 0
			? "grpdat\\CSel\\stage_thumb00.dds"
			: "grpdat\\CSel\\stage_thumb01.dds";

		std::vector<uint8_t> bytes;
		std::string modPath;

		if (!ModFiles::Find(modKey, modPath) || !ReadWholeFile(modPath, bytes) || bytes.empty())
			DataArchive::Read("CSel", file, bytes);

		if (!bytes.empty())
			DdsImage::Decode(bytes, g_sheets[sheetIndex]);
	}

	if (g_sheets[sheetIndex].width <= 0 || g_sheets[sheetIndex].height <= 0)
		return false;

	out = g_sheets[sheetIndex];
	return true;
}

int StageSelTexOf(int slot)
{
	std::string body;

	if (slot < 0 || !BgListOverride::Body(slot, body))
		return -1;

	const size_t at = body.find("StageSelTex");

	if (at == std::string::npos)
		return -1;

	const size_t equals = body.find('=', at);

	if (equals == std::string::npos)
		return -1;

	return atoi(body.c_str() + equals + 1);
}

bool DecodeFromSheet(int slot, DdsImage::Image& out)
{
	const int cell = StageSelTexOf(slot);

	if (cell < 0)
		return false;

	const int sheetIndex = cell >= kSecondSheet ? 1 : 0;
	const int local = cell >= kSecondSheet ? cell - kSecondSheet : cell;

	DdsImage::Image sheet;

	if (!LoadPickerSheet(sheetIndex, sheet))
		return false;

	const int x = kFirstX + (local % kSheetColumns) * kPitchX;
	const int y = kFirstY + (local / kSheetColumns) * kPitchY;

	if (x + kCardWidth > sheet.width || y + kCardHeight > sheet.height)
		return false;

	out = ImageOps::Crop(sheet, ImageOps::Rect{ x, y, kCardWidth, kCardHeight });
	return out.width > 0 && out.height > 0;
}

bool DecodeCardBin(int id, DdsImage::Image& out)
{
	std::vector<uint8_t> raw;

	if (!ReadWholeFile(StageThumb::CardPath(id), raw) || raw.size() != kCardBytes)
		return false;

	out.width = kCardWidth;
	out.height = kCardHeight;
	out.pixels = std::move(raw);
	return true;
}

bool DecodeFolderThumb(const std::string& folder, DdsImage::Image& out)
{
	static constexpr const char* kNames[] = { "Thumbnail.png", "thumbnail.png", "Thumbnail.dds", "thumbnail.dds" };

	for (const char* name : kNames)
	{
		std::vector<uint8_t> bytes;

		if (!ReadWholeFile(folder + "\\" + name, bytes) || bytes.empty())
			continue;

		if (ImageDecode::Decode(bytes, out) && out.width > 0 && out.height > 0)
			return true;

		if ((DdsImage::Decode(bytes, out) || DdsImage::DecodePlain(bytes, out)) &&
			out.width > 0 && out.height > 0)
		{
			return true;
		}
	}

	return false;
}

bool DecodeStage(int slot, int id, bool yours, bool replaced, DdsImage::Image& out)
{
	if (yours && id >= 0)
	{
		if (DecodeCardBin(id, out))
			return true;

		const std::string folder = StageLibrary::FolderOf(id);

		if (!folder.empty() && DecodeFolderThumb(folder, out))
			return true;
	}

	if (replaced && slot >= 0)
	{
		char leaf[32] = {};
		sprintf_s(leaf, "Mods\\bg\\bg%03d", slot);

		if (DecodeFolderThumb(GetModRootPath(leaf), out))
			return true;
	}

	return DecodeFromSheet(slot, out);
}

IDirect3DTexture9* UploadTexture(const DdsImage::Image& image)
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

	const size_t rowBytes = static_cast<size_t>(image.width) * kChannels;

	for (int y = 0; y < image.height; ++y)
	{
		memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
			image.pixels.data() + static_cast<size_t>(y) * rowBytes, rowBytes);
	}

	texture->UnlockRect(0);
	return texture;
}

}

StageThumbnails::StageThumbnails()
	: m_job("stage thumbnails")
{
}

StageThumbnails::~StageThumbnails()
{
	Release();
}

void StageThumbnails::BeginFrame()
{
	m_uploads = 0;
	TakeDecoded();
}

void StageThumbnails::Release()
{
	for (auto& pair : m_entries)
	{
		if (pair.second.texture != nullptr)
		{
			TextureGraveyard::Bury(pair.second.texture);
			pair.second.texture = nullptr;
		}
	}

	m_entries.clear();
	m_decoded.reset();
	m_decoding = false;
}

void StageThumbnails::TakeDecoded()
{
	if (!m_decoding || !m_job.ConsumeFinished())
		return;

	m_decoding = false;
	const std::shared_ptr<Decoded> finished = m_decoded;
	m_decoded.reset();

	if (finished == nullptr)
		return;

	Entry& entry = m_entries[finished->key];

	if (!finished->ok)
	{
		entry.state = State::Missing;
		return;
	}

	IDirect3DTexture9* const texture = UploadTexture(finished->image);

	if (texture == nullptr)
	{
		entry.state = State::Missing;
		return;
	}

	if (entry.texture != nullptr)
		TextureGraveyard::Bury(entry.texture);

	entry.texture = texture;
	entry.width = finished->image.width;
	entry.height = finished->image.height;
	entry.state = State::Ready;
}

void StageThumbnails::StartDecoding(int key, int slot, int id, bool yours, bool replaced)
{
	if (m_decoding || m_uploads >= kUploadsPerFrame)
		return;

	Entry& entry = m_entries[key];

	if (entry.state != State::Unknown)
		return;

	auto decoded = std::make_shared<Decoded>();
	decoded->key = key;
	decoded->slot = slot;
	decoded->id = id;
	decoded->yours = yours;
	decoded->replaced = replaced;

	const bool started = m_job.Start([decoded]()
	{
		decoded->ok = DecodeStage(decoded->slot, decoded->id, decoded->yours, decoded->replaced, decoded->image);
		return true;
	});

	if (!started)
		return;

	++m_uploads;
	m_decoded = decoded;
	m_decoding = true;
	entry.state = State::Decoding;
}

bool StageThumbnails::Draw(ImDrawList* draw, int key, int slot, int id, bool yours, bool replaced,
	const ImVec2& corner, const ImVec2& size, bool fitWhole)
{
	if (draw == nullptr)
		return false;

	const auto found = m_entries.find(key);

	if (found == m_entries.end() || found->second.state == State::Unknown)
	{
		StartDecoding(key, slot, id, yours, replaced);
		return false;
	}

	const Entry& entry = found->second;

	if (entry.state != State::Ready || entry.texture == nullptr)
		return false;

	const ImTextureID texId = static_cast<ImTextureID>(reinterpret_cast<intptr_t>(entry.texture));
	const float imageAspect = static_cast<float>(entry.width) / (std::max)(1.0f, static_cast<float>(entry.height));
	const float boxAspect = size.x / (std::max)(1.0f, size.y);

	if (fitWhole)
	{
		float drawW = size.x;
		float drawH = size.x / imageAspect;

		if (drawH > size.y)
		{
			drawH = size.y;
			drawW = size.y * imageAspect;
		}

		const ImVec2 imgMin(corner.x + (size.x - drawW) * 0.5f, corner.y + (size.y - drawH) * 0.5f);
		draw->AddImage(texId, imgMin, ImVec2(imgMin.x + drawW, imgMin.y + drawH));
		return true;
	}

	ImVec2 uv0(0.0f, 0.0f);
	ImVec2 uv1(1.0f, 1.0f);

	if (imageAspect > boxAspect)
	{
		const float visible = boxAspect / imageAspect;
		const float margin = (1.0f - visible) * 0.5f;
		uv0.x = margin;
		uv1.x = 1.0f - margin;
	}
	else if (imageAspect < boxAspect)
	{
		const float visible = imageAspect / boxAspect;
		const float margin = (1.0f - visible) * 0.5f;
		uv0.y = margin;
		uv1.y = 1.0f - margin;
	}

	draw->AddImage(texId, corner, ImVec2(corner.x + size.x, corner.y + size.y), uv0, uv1);
	return true;
}
