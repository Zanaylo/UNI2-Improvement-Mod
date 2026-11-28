#pragma once

#include "Game/Audio/CoverPaths.h"
#include "Overlay/Widgets/ImageCache.h"

#include <imgui.h>

#include <map>
#include <string>
#include <utility>

class CoverArt
{
public:
	void BeginFrame();
	void Release();

	void Draw(CoverPaths::Kind kind, const std::string& name, const ImVec2& box);
	void DrawFile(const std::string& path, const std::string& fallbackName, const ImVec2& box);
	void DrawPlaceholder(const std::string& name, const ImVec2& box);
	bool Has(CoverPaths::Kind kind, const std::string& name);

	void Forget(CoverPaths::Kind kind, const std::string& name);
	void ForgetAll();

private:
	const std::string& PathOf(CoverPaths::Kind kind, const std::string& name);
	int HandleOf(const std::string& path, int longest);
	void ForgetFile(const std::string& path);

	ImageCache m_images;
	std::map<std::string, std::string> m_paths;
	std::map<std::pair<std::string, int>, int> m_handles;
};
