#include "Overlay/Widgets/CharaArtThumbnails.h"

#include "Core/FileSystem.h"
#include "Core/Formats/ImageOps.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/TextureGraveyard.h"
#include "Game/Audio/AnnouncerImport.h"
#include "Game/Audio/SoundOwners.h"
#include "Game/Files/DataArchive.h"
#include "Game/Files/ModFiles.h"
#include "Screens/PatEdit.h"

#include <d3d9.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char* kGaugeFolder = "grpdat\\Cockpit\\chara";
constexpr const char* kGaugePattern = "gauge_chr%03d.dds";
constexpr const char* kCustomizeFolder = "grpdat\\Customize";
constexpr const char* kCustomizeIconPat = "customize_icon00.pat";
constexpr int kGaugeLeftTop = 0;
constexpr int kGaugeLeftBottom = 112;
constexpr int kGaugeRightTop = 112;
constexpr int kGaugeRightBottom = 221;
constexpr int kUploadsPerFrame = 4;
constexpr int kChannels = 4;
constexpr uint8_t kSolidAlpha = 240;
constexpr uint8_t kAlphaThreshold = 16;
constexpr int kCropMargin = 4;

bool FindAlphaBounds(const DdsImage::Image& image, int top, int bottom, uint8_t threshold, ImageOps::Rect& out)
{
	const int yStart = (std::max)(0, top);
	const int yEnd = (std::min)(image.height, bottom);

	int minX = image.width;
	int minY = yEnd;
	int maxX = -1;
	int maxY = -1;

	for (int y = yStart; y < yEnd; ++y)
	{
		const uint8_t* const row = image.pixels.data() + static_cast<size_t>(y) * image.width * kChannels;

		for (int x = 0; x < image.width; ++x)
		{
			if (row[x * kChannels + 3] < threshold)
				continue;

			minX = (std::min)(minX, x);
			minY = (std::min)(minY, y);
			maxX = (std::max)(maxX, x + 1);
			maxY = (std::max)(maxY, y + 1);
		}
	}

	if (maxX <= minX || maxY <= minY)
		return false;

	minX = (std::max)(0, minX - kCropMargin);
	minY = (std::max)(yStart, minY - kCropMargin);
	maxX = (std::min)(image.width, maxX + kCropMargin);
	maxY = (std::min)(yEnd, maxY + kCropMargin);

	out = { minX, minY, maxX - minX, maxY - minY };
	return true;
}

bool DecodeFighterGauge(int chara, bool faceLeft, DdsImage::Image& out)
{
	char file[48] = {};
	sprintf_s(file, kGaugePattern, chara);

	std::vector<uint8_t> bytes;
	std::string modPath;
	const std::string gamePath = std::string(kGaugeFolder) + "\\" + file;

	if (!ModFiles::Find(gamePath.c_str(), modPath) || !ReadWholeFile(modPath, bytes) || bytes.empty())
	{
		if (!DataArchive::Read(kGaugeFolder, file, bytes))
			return false;
	}

	DdsImage::Image sheet;

	if (!DdsImage::Decode(bytes, sheet) || sheet.width <= 0 || sheet.height <= 0)
		return false;

	const int top = faceLeft ? kGaugeRightTop : kGaugeLeftTop;
	const int bottom = faceLeft ? kGaugeRightBottom : kGaugeLeftBottom;
	ImageOps::Rect bounds = {};

	if (!FindAlphaBounds(sheet, top, bottom, kSolidAlpha, bounds) &&
		!FindAlphaBounds(sheet, top, bottom, kAlphaThreshold, bounds))
	{
		return false;
	}

	out = ImageOps::Crop(sheet, bounds);
	return out.width > 0 && out.height > 0;
}

bool ReadCustomizeIconPat(std::vector<uint8_t>& out)
{
	std::string modPath;

	if (ModFiles::Find("grpdat\\Customize\\customize_icon00.pat", modPath) &&
		ReadWholeFile(modPath, out) && !out.empty())
	{
		return true;
	}

	const std::string mbtlPat = AnnouncerImport::PackFolder() + "\\grpdat\\Customize\\customize_icon00.pat";

	if (ReadWholeFile(mbtlPat, out) && !out.empty())
		return true;

	return DataArchive::Read(kCustomizeFolder, kCustomizeIconPat, out);
}

bool DecodeAnnouncerIcon(int owner, DdsImage::Image& out)
{
	std::vector<uint8_t> bytes;

	if (!ReadCustomizeIconPat(bytes))
		return false;

	PatEdit::Layout layout;

	if (!PatEdit::Survey(bytes, layout))
		return false;

	char partName[32] = {};
	sprintf_s(partName, "icon00_%03d", owner);

	const PatEdit::Part* const part = PatEdit::FindPartNamed(layout, partName);

	if (part == nullptr || !PatEdit::CutPart(bytes, layout, *part, out))
		return false;

	return out.width > 0 && out.height > 0;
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

void CoverUv(int imageW, int imageH, const ImVec2& box, bool topBiased, ImVec2& outUv0, ImVec2& outUv1)
{
	outUv0 = ImVec2(0.0f, 0.0f);
	outUv1 = ImVec2(1.0f, 1.0f);

	if (imageW <= 0 || imageH <= 0 || box.x <= 0.0f || box.y <= 0.0f)
		return;

	const float imageAspect = static_cast<float>(imageW) / static_cast<float>(imageH);
	const float boxAspect = box.x / box.y;

	if (imageAspect > boxAspect)
	{
		const float visible = boxAspect / imageAspect;
		const float margin = (1.0f - visible) * 0.5f;
		outUv0.x = margin;
		outUv1.x = 1.0f - margin;
	}
	else if (imageAspect < boxAspect)
	{
		const float visible = imageAspect / boxAspect;
		const float top = topBiased ? (1.0f - visible) * 0.15f : (1.0f - visible) * 0.5f;
		outUv0.y = top;
		outUv1.y = top + visible;
	}
}

}

CharaArtThumbnails::CharaArtThumbnails()
	: m_job("chara art thumbnails")
{
}

CharaArtThumbnails::~CharaArtThumbnails()
{
	Release();
}

void CharaArtThumbnails::BeginFrame()
{
	m_uploads = 0;
	TakeDecoded();
}

void CharaArtThumbnails::Release()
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

void CharaArtThumbnails::TakeDecoded()
{
	if (!m_decoding || !m_job.ConsumeFinished())
		return;

	m_decoding = false;
	const std::shared_ptr<Decoded> finished = m_decoded;
	m_decoded.reset();

	if (finished == nullptr)
		return;

	Entry& entry = m_entries[Key(finished->owner, finished->faceLeft)];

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

void CharaArtThumbnails::StartDecoding(int owner, bool faceLeft)
{
	if (m_decoding || m_uploads >= kUploadsPerFrame)
		return;

	const Key key(owner, faceLeft);
	Entry& entry = m_entries[key];

	if (entry.state != State::Unknown)
		return;

	auto decoded = std::make_shared<Decoded>();
	decoded->owner = owner;
	decoded->faceLeft = faceLeft;

	const bool started = m_job.Start([decoded]()
	{
		if (SoundOwners::IsFighter(decoded->owner))
		{
			decoded->ok = DecodeFighterGauge(decoded->owner, decoded->faceLeft, decoded->image) ||
				DecodeAnnouncerIcon(decoded->owner, decoded->image);
		}
		else
		{
			decoded->ok = DecodeAnnouncerIcon(decoded->owner, decoded->image);
		}

		return true;
	});

	if (!started)
		return;

	++m_uploads;
	m_decoded = decoded;
	m_decoding = true;
	entry.state = State::Decoding;
}

bool CharaArtThumbnails::Draw(ImDrawList* draw, int owner, const ImVec2& corner, const ImVec2& size, bool faceLeft)
{
	if (draw == nullptr || owner < 0)
		return false;

	const bool useLeft = SoundOwners::IsFighter(owner) && faceLeft;
	const Key key(owner, useLeft);
	const auto found = m_entries.find(key);

	if (found == m_entries.end() || found->second.state == State::Unknown)
	{
		StartDecoding(owner, useLeft);
		return false;
	}

	const Entry& entry = found->second;

	if (entry.state != State::Ready || entry.texture == nullptr)
		return false;

	const ImTextureID texId = static_cast<ImTextureID>(reinterpret_cast<intptr_t>(entry.texture));

	if (!SoundOwners::IsFighter(owner) && entry.height > entry.width)
	{
		const float uvTop = 0.02f;
		const float uvBottom = 0.62f;
		const float cropH = static_cast<float>(entry.height) * (uvBottom - uvTop);
		const float cropAspect = static_cast<float>(entry.width) / (std::max)(1.0f, cropH);

		float drawW = size.y * cropAspect;
		float drawH = size.y;

		if (drawW > size.x)
		{
			drawW = size.x;
			drawH = size.x / cropAspect;
		}

		const ImVec2 imgMin(corner.x + (size.x - drawW) * 0.5f, corner.y + (size.y - drawH) * 0.5f);
		const ImVec2 imgMax(imgMin.x + drawW, imgMin.y + drawH);
		draw->AddImage(texId, imgMin, imgMax, ImVec2(0.0f, uvTop), ImVec2(1.0f, uvBottom));
		return true;
	}

	ImVec2 uv0;
	ImVec2 uv1;
	CoverUv(entry.width, entry.height, size, false, uv0, uv1);

	const ImVec2 bottomRight(corner.x + size.x, corner.y + size.y);
	draw->AddImage(texId, corner, bottomRight, uv0, uv1);
	return true;
}
