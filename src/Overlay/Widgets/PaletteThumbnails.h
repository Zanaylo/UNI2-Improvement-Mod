#pragma once

#include "Core/BackgroundJob.h"
#include "Game/Customize/SheetSamples.h"

#include <imgui.h>

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

struct IDirect3DTexture9;

class PaletteThumbnails
{
public:
	PaletteThumbnails();

	void BeginFrame();
	void Release();
	void ForgetPalettes();

	bool DrawCard(ImDrawList* draw, int chara, const uint8_t* rgba, const ImVec2& corner, const ImVec2& size);
	bool DrawSheet(int chara, const uint8_t* rgba, float maxWidth, int set = 0);

private:
	enum class SheetState
	{
		Unknown,
		Decoding,
		Ready,
		Missing,
	};

	struct Sheet
	{
		SheetState state = SheetState::Unknown;
		SheetSamples::Samples card;
		SheetSamples::Samples large;
	};

	struct Decoded
	{
		int chara = -1;
		int set = 0;
		SheetSamples::Samples card;
		SheetSamples::Samples large;
	};

	struct Thumbnail
	{
		IDirect3DTexture9* texture = nullptr;
		int lastFrame = 0;
	};

	Sheet* SheetFor(int chara, int set);
	void TakeDecoded();
	void StartDecoding(int chara, int set, bool withLarge);
	void KeepLarge(size_t slot);

	IDirect3DTexture9* TextureFor(const uint8_t* rgba, const SheetSamples::Samples& samples);
	void MakeRoom();

	IDirect3DTexture9* LargeFor(int chara, int set, const uint8_t* rgba, const SheetSamples::Samples& samples);

	std::vector<Sheet> m_sheets;
	std::vector<size_t> m_largeSlots;
	std::unordered_map<const uint8_t*, Thumbnail> m_cards;

	IDirect3DTexture9* m_large = nullptr;
	uint8_t m_largePalette[256 * 4] = {};
	int m_largeChara = -1;
	int m_largeSet = -1;

	std::shared_ptr<Decoded> m_decoded;
	BackgroundJob m_decodeJob;

	int m_frame = 0;
	int m_uploads = 0;
	bool m_decoding = false;
};
