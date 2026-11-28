#include "Overlay/Panels/MiscPanel.h"

#include "Core/Formats/ImageOps.h"
#include "Core/Text/Language.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/TextureGraveyard.h"
#include "Game/Customize/PortraitCatalog.h"
#include "Game/Customize/PortraitChoices.h"
#include "Game/Customize/PortraitCompose.h"
#include "Game/Customize/PortraitDownload.h"
#include "Game/Customize/PortraitLibrary.h"
#include "Game/Customize/PortraitStyles.h"
#include "Game/Tables/CharaTables.h"
#include "Overlay/Widgets/BoldText.h"
#include "Overlay/Widgets/ComboNav.h"
#include "Overlay/Widgets/ListRow.h"
#include "Overlay/Widgets/ModStyle.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"

#include <d3d9.h>
#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr const char* kGameArt = "UNI2";
constexpr const char* kEveryoneHint = "Pick one style";
constexpr int kGameOption = 0;

constexpr float kSidebarWidth = 265.0f;
constexpr float kRowThumbW = 56.0f;
constexpr float kRowThumbH = 42.0f;
constexpr float kHeaderThumbW = 68.0f;
constexpr float kHeaderThumbH = 50.0f;
constexpr float kCardWidth = 156.0f;
constexpr float kCardHeight = 196.0f;
constexpr float kCardInset = 8.0f;
constexpr float kRounding = 6.0f;
constexpr float kMinBodyHeight = 220.0f;
constexpr int kGamePreviewMaxSide = 256;
constexpr uint8_t kPreviewAlphaMin = 12;

bool TrimAndScale(const DdsImage::Image& source, DdsImage::Image& out)
{
	if (source.width <= 0 || source.height <= 0 || source.pixels.empty())
		return false;

	int minX = source.width;
	int minY = source.height;
	int maxX = -1;
	int maxY = -1;

	for (int y = 0; y < source.height; ++y)
	{
		const uint8_t* const row = source.pixels.data() + static_cast<size_t>(y) * source.width * 4;

		for (int x = 0; x < source.width; ++x)
		{
			if (row[x * 4 + 3] < kPreviewAlphaMin)
				continue;

			minX = (std::min)(minX, x);
			minY = (std::min)(minY, y);
			maxX = (std::max)(maxX, x + 1);
			maxY = (std::max)(maxY, y + 1);
		}
	}

	const DdsImage::Image cropped = (maxX > minX && maxY > minY)
		? ImageOps::Crop(source, ImageOps::Rect{ minX, minY, maxX - minX, maxY - minY })
		: source;

	const int longest = (std::max)(cropped.width, cropped.height);

	if (longest <= kGamePreviewMaxSide)
	{
		out = cropped;
		return true;
	}

	const double scale = static_cast<double>(kGamePreviewMaxSide) / static_cast<double>(longest);
	const int targetW = (std::max)(1, static_cast<int>(cropped.width * scale + 0.5));
	const int targetH = (std::max)(1, static_cast<int>(cropped.height * scale + 0.5));

	out = ImageOps::Resized(cropped, targetW, targetH);
	return out.width > 0 && out.height > 0;
}

IDirect3DTexture9* UploadPreviewTexture(const DdsImage::Image& image)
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

	const size_t rowBytes = static_cast<size_t>(image.width) * 4;

	for (int y = 0; y < image.height; ++y)
	{
		memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
			image.pixels.data() + static_cast<size_t>(y) * rowBytes, rowBytes);
	}

	texture->UnlockRect(0);
	return texture;
}

constexpr ImU32 kThumbBackdrop = IM_COL32(0x18, 0x18, 0x1c, 255);
constexpr ImU32 kBadgeActiveBg = IM_COL32(0x10, 0x6b, 0x4b, 225);
constexpr ImU32 kBadgeActiveText = IM_COL32(0xa7, 0xf3, 0xd0, 255);
constexpr ImU32 kBadgeDownloadBg = IM_COL32(0x78, 0x50, 0x12, 225);
constexpr ImU32 kBadgeDownloadText = IM_COL32(0xfd, 0xe6, 0x8a, 255);

const char* StyleLabel(int option)
{
	return option == kGameOption ? kGameArt : PortraitStyles::Name(option - 1);
}

bool ContainsNoCase(const char* haystack, const char* needle)
{
	if (needle == nullptr || needle[0] == '\0')
		return true;

	if (haystack == nullptr)
		return false;

	const size_t hayLen = strlen(haystack);
	const size_t needleLen = strlen(needle);

	if (needleLen > hayLen)
		return false;

	for (size_t at = 0; at + needleLen <= hayLen; ++at)
	{
		if (_strnicmp(haystack + at, needle, needleLen) == 0)
			return true;
	}

	return false;
}

void DrawPillBadge(ImDrawList* draw, const ImVec2& topRight, const char* text, ImU32 bg, ImU32 fg)
{
	const ImVec2 size = ImGui::CalcTextSize(text);
	const float padX = Ui::Scaled(6.0f);
	const float padY = Ui::Scaled(2.0f);
	const ImVec2 boxMin(topRight.x - size.x - padX * 2.0f, topRight.y);
	const ImVec2 boxMax(topRight.x, topRight.y + size.y + padY * 2.0f);

	draw->AddRectFilled(boxMin, boxMax, bg, Ui::Scaled(4.0f));
	draw->AddText(ImVec2(boxMin.x + padX, boxMin.y + padY), fg, text);
}

}

MiscPanel::MiscPanel()
	: m_gameArtJob("portrait game previews")
{
}

MiscPanel::~MiscPanel()
{
	OnClosed();
}

void MiscPanel::ReleaseGameArts()
{
	for (auto& pair : m_gameArts)
	{
		if (pair.second.texture != nullptr)
		{
			TextureGraveyard::Bury(pair.second.texture);
			pair.second.texture = nullptr;
		}
	}

	m_gameArts.clear();
	m_decodedArt.reset();
	m_decodingGameArt = false;
}

void MiscPanel::TakeDecodedGameArt()
{
	if (!m_decodingGameArt || !m_gameArtJob.ConsumeFinished())
		return;

	m_decodingGameArt = false;
	const std::shared_ptr<DecodedArt> finished = m_decodedArt;
	m_decodedArt.reset();

	if (finished == nullptr)
		return;

	GamePreview& entry = m_gameArts[finished->id];

	if (!finished->ok)
	{
		entry.state = PreviewState::Missing;
		return;
	}

	IDirect3DTexture9* const texture = UploadPreviewTexture(finished->image);

	if (texture == nullptr)
	{
		entry.state = PreviewState::Missing;
		return;
	}

	if (entry.texture != nullptr)
		TextureGraveyard::Bury(entry.texture);

	entry.texture = texture;
	entry.width = finished->image.width;
	entry.height = finished->image.height;
	entry.state = PreviewState::Ready;
}

bool MiscPanel::DrawGameArtPreview(ImDrawList* draw, const PortraitCatalog::Art& art,
	const ImVec2& corner, const ImVec2& size)
{
	const std::string key(art.id);
	GamePreview& entry = m_gameArts[key];

	if (entry.state == PreviewState::Unknown)
	{
		if (!m_decodingGameArt)
		{
			auto decoded = std::make_shared<DecodedArt>();
			decoded->id = key;
			decoded->art = &art;

			if (m_gameArtJob.Start([decoded]()
			{
				DdsImage::Image full;
				decoded->ok = PortraitLibrary::Load(*decoded->art, full) && TrimAndScale(full, decoded->image);
				return true;
			}))
			{
				m_decodedArt = decoded;
				m_decodingGameArt = true;
				entry.state = PreviewState::Decoding;
			}
		}

		return false;
	}

	if (entry.state != PreviewState::Ready || entry.texture == nullptr)
		return false;

	const float imageAspect = static_cast<float>(entry.width) / (std::max)(1.0f, static_cast<float>(entry.height));
	float drawW = size.x;
	float drawH = size.x / imageAspect;

	if (drawH > size.y)
	{
		drawH = size.y;
		drawW = size.y * imageAspect;
	}

	const ImVec2 imgMin(corner.x + (size.x - drawW) * 0.5f, corner.y + (size.y - drawH) * 0.5f);
	draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(entry.texture)),
		imgMin, ImVec2(imgMin.x + drawW, imgMin.y + drawH));
	return true;
}

void MiscPanel::OnClosed()
{
	m_portraits.Release();
	m_artPreviews.Release();
	ReleaseGameArts();
}

void MiscPanel::Draw()
{
	m_portraits.BeginFrame();
	m_artPreviews.BeginFrame();
	TakeDecodedGameArt();

	if (!m_portraitsSeen)
	{
		m_portraitsSeen = true;
		PortraitCompose::Refresh();
	}

	const int charaCount = CharaTables::GetCharaCount();

	if (m_selectedChara < 0 || m_selectedChara >= charaCount)
		m_selectedChara = 0;

	DrawToolbar();
	ImGui::Separator();

	const float bodyHeight = (std::max)(Ui::Scaled(kMinBodyHeight), ImGui::GetContentRegionAvail().y);

	DrawCharacterList(Ui::Scaled(kSidebarWidth), bodyHeight);
	ImGui::SameLine();
	DrawArtPane(bodyHeight);
}

void MiscPanel::DrawToolbar()
{
	UiText::Muted("Pick the art each character wears on character select, the versus screen, the battle gauge, "
		"the winner screen and the main menu.");

	ImGui::Spacing();
	DrawPortraitDownload();
	ImGui::SameLine(0.0f, Ui::Scaled(16.0f));
	DrawPortraitStyle();
	DrawPortraitStatus();
}

void MiscPanel::DrawPortraitDownload()
{
	const bool linked = PortraitDownload::HasLink();

	ImGui::BeginDisabled(PortraitDownload::IsBusy() || !linked);

	if (ImGui::Button(TrLabel("Download the portrait pack")))
		PortraitDownload::BeginAll();

	ImGui::EndDisabled();

	ImGui::SameLine();
	UiText::Help(linked ? "Fetches every art that is not in the game, about 120 MB, once. Picking one of them fetches "
		"the pack too." : "No link to the portrait pack is set yet. Put it in [Portraits] PackUrl of UNI2_IM.ini.");
}

void MiscPanel::DrawPortraitStatus()
{
	if (PortraitDownload::IsBusy())
	{
		ImGui::ProgressBar(PortraitDownload::Progress() / 100.0f, Ui::Scaled(260.0f, 0.0f));
		ImGui::SameLine();
		UiText::Warn("%s", PortraitDownload::StatusText().c_str());
	}
	else if (PortraitDownload::Progress() > 0)
	{
		UiText::Muted("%s", PortraitDownload::StatusText().c_str());
	}

	if (PortraitCompose::IsBusy())
	{
		ImGui::ProgressBar(PortraitCompose::Progress() / 100.0f, Ui::Scaled(260.0f, 0.0f));
		ImGui::SameLine();
		UiText::Warn("%s", PortraitCompose::StatusText().c_str());
	}
	else if (PortraitCompose::Progress() > 0)
	{
		UiText::Muted("%s", PortraitCompose::StatusText().c_str());
	}
}

void MiscPanel::DrawPortraitStyle()
{
	const int options = PortraitStyles::Count() + 1;

	ImGui::SetNextItemWidth(Ui::Scaled(190.0f));

	if (ImGui::BeginCombo(TrLabel("Everyone"), m_portraitStyle < 0 ? Tr(kEveryoneHint) : StyleLabel(m_portraitStyle)))
	{
		for (int option = 0; option < options; ++option)
		{
			const bool selected = option == m_portraitStyle;

			if (ImGui::Selectable(StyleLabel(option), selected))
				WearStyle(option);

			ComboNav::KeepSelectedInView(selected);
		}

		ImGui::EndCombo();
	}

	ImGui::SameLine();
	UiText::Help("Gives every character the same kind of art. A character without it wears UNI2's.");

	const int steps = ComboNav::WheelSteps();

	if (steps == 0)
		return;

	const int target = std::clamp(m_portraitStyle + steps, 0, options - 1);

	if (target != m_portraitStyle)
		WearStyle(target);
}

void MiscPanel::DrawCharacterMenu(int chara)
{
	const PortraitCatalog::Art* const worn = PortraitCatalog::Find(PortraitChoices::Of(chara));

	if (ImGui::MenuItem(kGameArt, nullptr, worn == nullptr))
		PortraitCompose::Wear(chara, std::string());

	const std::vector<const PortraitCatalog::Art*> arts = PortraitCatalog::Of(chara);

	for (const PortraitCatalog::Art* art : arts)
	{
		if (ImGui::MenuItem(art->label, nullptr, art == worn))
			PortraitCompose::Wear(chara, art->id);
	}
}

void MiscPanel::DrawCharacterRow(int chara)
{
	const char* const name = CharaTables::Name(chara);

	if (name == nullptr || !ContainsNoCase(name, m_search))
		return;

	const bool selected = chara == m_selectedChara;
	const PortraitCatalog::Art* const worn = PortraitCatalog::Find(PortraitChoices::Of(chara));
	const char* const detail = worn == nullptr ? kGameArt : worn->label;
	const ImVec2 thumb = Ui::Scaled(kRowThumbW, kRowThumbH);
	const float wrap = (std::max)(Ui::Scaled(90.0f),
		ImGui::GetContentRegionAvail().x - thumb.x - Ui::Scaled(18.0f));

	ImGui::PushID(chara);

	if (ListRow::Begin(selected, thumb.y))
		m_selectedChara = chara;

	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + thumb.x, corner.y + thumb.y);

	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, Ui::Scaled(4.0f));

	if (m_portraits.Draw(draw, chara, corner, thumb, false))
	{
		draw->AddRect(corner, bottomRight,
			ImGui::GetColorU32(worn != nullptr ? ModStyle::kAccent : ModStyle::kCardEdge),
			Ui::Scaled(4.0f));
		ImGui::Dummy(thumb);
	}
	else
	{
		m_artPreviews.DrawPlaceholder(name, thumb);
	}

	ImGui::SameLine();
	ListRow::Texts(name, detail, wrap);

	if (ImGui::BeginPopup(ListRow::kMenu))
	{
		DrawCharacterMenu(chara);
		ImGui::EndPopup();
	}

	ImGui::PopID();
}

void MiscPanel::DrawCharacterList(float width, float height)
{
	if (!ImGui::BeginChild("##portraitChars", ImVec2(width, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##charasearch", Tr("Search character"), m_search, sizeof(m_search));
	ImGui::Spacing();

	const int count = CharaTables::GetCharaCount();

	for (int chara = 0; chara < count; ++chara)
		DrawCharacterRow(chara);

	ImGui::EndChild();
}

void MiscPanel::DrawArtCard(int chara, const PortraitCatalog::Art* art, bool active, const ImVec2& cardSize)
{
	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + cardSize.x, corner.y + cardSize.y);
	const float inset = Ui::Scaled(kCardInset);
	const float textAreaH = ImGui::GetTextLineHeightWithSpacing() * 1.9f;
	const ImVec2 picCorner(corner.x + inset, corner.y + inset);
	const ImVec2 picSize(cardSize.x - inset * 2.0f, cardSize.y - inset * 2.0f - textAreaH);
	const ImVec2 picMax(picCorner.x + picSize.x, picCorner.y + picSize.y);

	ImGui::PushID(art == nullptr ? "__uni2" : art->id);
	ImGui::BeginGroup();

	const bool preHover = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
		ImGui::IsMouseHoveringRect(corner, bottomRight);
	const ImVec4 bg = active ? ImVec4(0.08f, 0.17f, 0.14f, 1.0f)
		: (preHover ? ImVec4(0.12f, 0.16f, 0.15f, 1.0f) : ModStyle::kCard);

	draw->AddRectFilled(corner, bottomRight, ImGui::GetColorU32(bg), Ui::Scaled(kRounding));
	draw->AddRectFilled(picCorner, picMax, kThumbBackdrop, Ui::Scaled(4.0f));

	if (art == nullptr)
	{
		if (!m_portraits.Draw(draw, chara, picCorner, picSize, false))
		{
			ImGui::SetCursorScreenPos(picCorner);
			m_artPreviews.DrawPlaceholder(CharaTables::Name(chara), picSize);
		}
	}
	else if (art->source == PortraitCatalog::Source_Game)
	{
		if (!DrawGameArtPreview(draw, *art, picCorner, picSize))
		{
			ImGui::SetCursorScreenPos(picCorner);
			m_artPreviews.DrawPlaceholder(art->label, picSize);
		}
	}
	else if (art->source == PortraitCatalog::Source_Pack && PortraitLibrary::IsReady(*art))
	{
		ImGui::SetCursorScreenPos(picCorner);
		m_artPreviews.DrawFile(PortraitLibrary::PathOf(*art), art->label, picSize);
	}
	else
	{
		ImGui::SetCursorScreenPos(picCorner);
		m_artPreviews.DrawPlaceholder(art->label, picSize);
	}

	ImGui::SetCursorScreenPos(corner);
	const bool clicked = ImGui::InvisibleButton("##artcard", cardSize);
	const bool hovered = ImGui::IsItemHovered();

	const ImVec4 edge = active ? ModStyle::kAccent
		: (hovered ? ModStyle::kAccentBright : ModStyle::kCardEdge);

	draw->AddRect(corner, bottomRight, ImGui::GetColorU32(edge), Ui::Scaled(kRounding),
		active ? Ui::Scaled(2.0f) : 1.0f);

	const ImVec2 badgeTopRight(picMax.x - Ui::Scaled(4.0f), picCorner.y + Ui::Scaled(4.0f));

	if (active)
		DrawPillBadge(draw, badgeTopRight, Tr("Active"), kBadgeActiveBg, kBadgeActiveText);
	else if (art != nullptr && !PortraitLibrary::IsReady(*art))
		DrawPillBadge(draw, badgeTopRight, Tr("Download"), kBadgeDownloadBg, kBadgeDownloadText);

	const char* const label = art == nullptr ? kGameArt : art->label;
	const ImVec2 textPos(corner.x + inset, picMax.y + Ui::Scaled(6.0f));

	draw->PushClipRect(ImVec2(corner.x + inset, picMax.y), ImVec2(bottomRight.x - inset, bottomRight.y - inset * 0.5f), true);
	BoldText::Draw(draw, textPos, ImGui::GetColorU32(active ? ModStyle::kAccentBright : ModStyle::kText), label);
	draw->PopClipRect();

	ImGui::EndGroup();

	if (clicked)
		PortraitCompose::Wear(chara, art == nullptr ? std::string() : art->id);

	ImGui::PopID();
}

void MiscPanel::DrawArtPane(float height)
{
	if (!ImGui::BeginChild("##portraitArts", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
	{
		ImGui::EndChild();
		return;
	}

	const char* const name = CharaTables::Name(m_selectedChara);
	const PortraitCatalog::Art* const worn = PortraitCatalog::Find(PortraitChoices::Of(m_selectedChara));
	const ImVec2 headerThumb = Ui::Scaled(kHeaderThumbW, kHeaderThumbH);

	ImDrawList* const draw = ImGui::GetWindowDrawList();
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 bottomRight(corner.x + headerThumb.x, corner.y + headerThumb.y);
	draw->AddRectFilled(corner, bottomRight, kThumbBackdrop, Ui::Scaled(4.0f));

	if (m_portraits.Draw(draw, m_selectedChara, corner, headerThumb, false))
	{
		draw->AddRect(corner, bottomRight, ImGui::GetColorU32(ModStyle::kCardEdge), Ui::Scaled(4.0f));
		ImGui::Dummy(headerThumb);
	}
	else
	{
		m_artPreviews.DrawPlaceholder(name != nullptr ? name : "?", headerThumb);
	}

	ImGui::SameLine(0.0f, Ui::Scaled(12.0f));
	ImGui::BeginGroup();

	if (name != nullptr)
	{
		BoldText::Draw(draw, ImGui::GetCursorScreenPos(), ImGui::GetColorU32(ModStyle::kText), name);
		ImGui::Dummy(BoldText::Size(name));
	}

	if (worn != nullptr)
	{
		UiText::Good("Wearing: %s", worn->label);
		ImGui::SameLine();

		if (ImGui::SmallButton(TrLabel("Use UNI2's art")))
			PortraitCompose::Wear(m_selectedChara, std::string());
	}
	else
	{
		UiText::Muted("Wearing: %s", kGameArt);
	}

	ImGui::EndGroup();
	ImGui::Separator();
	ImGui::Spacing();

	const std::vector<const PortraitCatalog::Art*> arts = PortraitCatalog::Of(m_selectedChara);
	const ImVec2 cardSize = Ui::Scaled(kCardWidth, kCardHeight);
	const float spacing = Ui::Scaled(10.0f);
	const float avail = ImGui::GetContentRegionAvail().x;
	const int columns = (std::max)(1, static_cast<int>((avail + spacing) / (cardSize.x + spacing)));

	std::vector<const PortraitCatalog::Art*> items;
	items.reserve(arts.size() + 1);
	items.push_back(nullptr);

	for (const PortraitCatalog::Art* art : arts)
		items.push_back(art);

	for (size_t i = 0; i < items.size(); ++i)
	{
		if (static_cast<int>(i) % columns != 0)
			ImGui::SameLine(0.0f, spacing);

		const PortraitCatalog::Art* const art = items[i];
		const bool active = art == worn;

		DrawArtCard(m_selectedChara, art, active, cardSize);
	}

	if (arts.empty())
	{
		ImGui::Spacing();
		UiText::Muted("No alternate portraits in the catalog for this character.");
	}

	ImGui::EndChild();
}

void MiscPanel::WearStyle(int option)
{
	m_portraitStyle = option;
	const int count = CharaTables::GetCharaCount();

	for (int chara = 0; chara < count; ++chara)
	{
		const PortraitCatalog::Art* const art = PortraitStyles::For(chara, option - 1);
		PortraitCompose::Wear(chara, art == nullptr ? std::string() : art->id);
	}
}
