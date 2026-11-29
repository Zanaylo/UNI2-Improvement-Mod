#pragma once

#include <Windows.h>

#include <string>

struct IDirect3DDevice9;

namespace Rml
{
	class Context;
	class ElementDocument;
}

namespace RmlHost
{
	struct Cost
	{
		double lastMs = 0.0;
		double averageMs = 0.0;
		int samples = 0;
	};

	void OnRender(IDirect3DDevice9* device);
	void OnDeviceLost();
	void Shutdown();

	bool HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM backBufferLParam, bool overlayHasMouse);
	bool WantsInput();
	bool WantsTextInput();

	Rml::Context* Context();
	bool LoadFont(const std::string& path, const std::string& family, bool fallback);
	void SetInteractive(Rml::ElementDocument* document, bool interactive);
	bool IsInteractive(const Rml::ElementDocument* document);

	void SetTestVisible(bool visible);
	bool IsTestVisible();

	const char* StatusText();
	Cost FrameCost();
}
