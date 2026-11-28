#include "Overlay/Widgets/CoverArt.h"

#include "Game/Audio/MusicAlbums.h"
#include "Game/Audio/MusicCovers.h"
#include "Overlay/Widgets/UiScale.h"

#include <imgui.h>

#include <algorithm>

namespace {

constexpr float kRounding = 4.0f;
const ImVec4 kPlaceholderFill = ImVec4(0.18f, 0.18f, 0.22f, 1.0f);

std::string KeyOf(CoverPaths::Kind kind, const std::string& name)
{
	return (kind == CoverPaths::Kind::Soundpack ? "pack:" : "tag:") + name;
}

}

void CoverArt::BeginFrame()
{
	m_images.BeginFrame();
}

void CoverArt::Release()
{
	m_images.Release();
}

void CoverArt::Draw(CoverPaths::Kind kind, const std::string& name, const ImVec2& box)
{
	DrawFile(PathOf(kind, name), name, box);
}

void CoverArt::DrawFile(const std::string& path, const std::string& fallbackName, const ImVec2& box)
{
	const int longest = static_cast<int>((std::max)(box.x, box.y) + 0.5f);
	ImTextureID texture = {};
	int width = 0;
	int height = 0;

	if (path.empty() || !m_images.Get(HandleOf(path, longest), texture, width, height) || width <= 0 || height <= 0)
	{
		DrawPlaceholder(fallbackName, box);
		return;
	}

	const float scale = (std::min)(box.x / width, box.y / height);
	const ImVec2 size(width * scale, height * scale);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 at(corner.x + (box.x - size.x) * 0.5f, corner.y + (box.y - size.y) * 0.5f);

	ImGui::GetWindowDrawList()->AddImage(texture, at, ImVec2(at.x + size.x, at.y + size.y));
	ImGui::Dummy(box);
}

void CoverArt::DrawPlaceholder(const std::string& name, const ImVec2& box)
{
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const ImVec2 far = ImVec2(corner.x + box.x, corner.y + box.y);
	ImDrawList* const list = ImGui::GetWindowDrawList();

	list->AddRectFilled(corner, far, ImGui::GetColorU32(kPlaceholderFill), Ui::Scaled(kRounding));

	const std::string initials = MusicAlbums::Initials(name);
	const ImVec2 size = ImGui::CalcTextSize(initials.c_str());
	list->AddText(ImVec2(corner.x + (box.x - size.x) * 0.5f, corner.y + (box.y - size.y) * 0.5f),
		ImGui::GetColorU32(ImGuiCol_TextDisabled), initials.c_str());

	ImGui::Dummy(box);
}

bool CoverArt::Has(CoverPaths::Kind kind, const std::string& name)
{
	return !PathOf(kind, name).empty();
}

void CoverArt::Forget(CoverPaths::Kind kind, const std::string& name)
{
	const auto known = m_paths.find(KeyOf(kind, name));

	if (known == m_paths.end())
		return;

	ForgetFile(known->second);
	m_paths.erase(known);
}

void CoverArt::ForgetAll()
{
	for (const auto& handle : m_handles)
		m_images.Forget(handle.second);

	m_handles.clear();
	m_paths.clear();
}

const std::string& CoverArt::PathOf(CoverPaths::Kind kind, const std::string& name)
{
	const std::string key = KeyOf(kind, name);
	const auto known = m_paths.find(key);

	if (known != m_paths.end())
		return known->second;

	return m_paths.emplace(key, MusicCovers::Find(kind, name)).first->second;
}

int CoverArt::HandleOf(const std::string& path, int longest)
{
	const std::pair<std::string, int> key(path, longest);
	const auto known = m_handles.find(key);

	if (known != m_handles.end())
		return known->second;

	const int handle = m_images.Request(path, longest);
	m_handles.emplace(key, handle);
	return handle;
}

void CoverArt::ForgetFile(const std::string& path)
{
	for (auto handle = m_handles.begin(); handle != m_handles.end();)
	{
		if (handle->first.first != path)
		{
			++handle;
			continue;
		}

		m_images.Forget(handle->second);
		handle = m_handles.erase(handle);
	}
}
