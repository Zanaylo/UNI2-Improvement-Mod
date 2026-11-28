#pragma once

#include "Core/BackgroundJob.h"
#include "Core/Formats/DdsImage.h"
#include "Overlay/Widgets/CharaArtThumbnails.h"
#include "Overlay/Widgets/CoverArt.h"

#include <map>
#include <memory>
#include <string>

struct IDirect3DTexture9;

namespace PortraitCatalog
{
	struct Art;
}

class MiscPanel
{
public:
	MiscPanel();
	~MiscPanel();

	void Draw();
	void OnClosed();

private:
	enum class PreviewState
	{
		Unknown,
		Decoding,
		Ready,
		Missing,
	};

	struct GamePreview
	{
		PreviewState state = PreviewState::Unknown;
		IDirect3DTexture9* texture = nullptr;
		int width = 0;
		int height = 0;
	};

	struct DecodedArt
	{
		std::string id;
		const PortraitCatalog::Art* art = nullptr;
		DdsImage::Image image;
		bool ok = false;
	};

	void TakeDecodedGameArt();
	void ReleaseGameArts();
	bool DrawGameArtPreview(ImDrawList* draw, const PortraitCatalog::Art& art,
		const ImVec2& corner, const ImVec2& size);

	void DrawToolbar();
	void DrawPortraitDownload();
	void DrawPortraitStatus();
	void DrawPortraitStyle();
	void DrawCharacterList(float width, float height);
	void DrawCharacterRow(int chara);
	void DrawCharacterMenu(int chara);
	void DrawArtPane(float height);
	void DrawArtCard(int chara, const PortraitCatalog::Art* art, bool active, const ImVec2& cardSize);
	void WearStyle(int option);

	CharaArtThumbnails m_portraits;
	CoverArt m_artPreviews;

	std::map<std::string, GamePreview> m_gameArts;
	std::shared_ptr<DecodedArt> m_decodedArt;
	BackgroundJob m_gameArtJob;
	bool m_decodingGameArt = false;

	bool m_portraitsSeen = false;
	int m_selectedChara = 0;
	int m_portraitStyle = -1;
	char m_search[64] = {};
};
