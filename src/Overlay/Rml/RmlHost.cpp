#include "Overlay/Rml/RmlHost.h"

#include "Addons/AddonPaths.h"
#include "Core/FileSystem.h"
#include "Core/Input/WindowMessages.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Overlay12/OverlayCompositor.h"
#include "Overlay/Rml/RmlConvert.h"
#include "Overlay/Rml/RmlFocus.h"
#include "Overlay/Rml/RmlInput.h"
#include "Overlay/Rml/RmlRenderD3D9.h"
#include "Overlay/Rml/RmlSystem.h"
#include "Overlay/Widgets/OverlayFont.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include <d3d9.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

namespace {

constexpr char kContextName[] = "uni2-im";
constexpr char kFontFamily[] = "UNI2";
constexpr char kInputAttribute[] = "data-uni2-input";
constexpr int kFallbackWidth = 1280;
constexpr int kFallbackHeight = 720;
constexpr int kCostWindow = 120;

constexpr char kTestDocument[] = R"(<rml>
<head>
<style>
body { position: absolute; top: 120dp; right: 60dp; width: 510dp; padding: 24dp; font-family: UNI2;
	font-size: 24dp; color: #EBF2EE; background-color: #131916F2; border: 3dp #10B981; border-radius: 15dp; }
h1 { display: block; font-size: 33dp; font-weight: bold; color: #10B981; margin-bottom: 12dp; }
p { display: block; margin-bottom: 18dp; }
.track { display: block; height: 15dp; background-color: #2A3330; border-radius: 8dp; margin-bottom: 21dp; }
.bar { display: block; height: 15dp; width: 10%; background-color: #10B981; border-radius: 8dp;
	animation: 1.5s cubic-in-out infinite alternate grow; }
@keyframes grow { from { width: 10%; } to { width: 100%; } }
button { display: inline-block; padding: 9dp 21dp; background-color: #10B981; color: #08110D; border-radius: 9dp;
	font-weight: bold; cursor: pointer; }
button:hover { background-color: #34D399; }
button:active { background-color: #059669; }
input.text { display: block; width: 100%; margin-top: 18dp; padding: 9dp; background-color: #0B0F0D;
	border: 2dp #2A3330; border-radius: 6dp; color: #EBF2EE; }
input.text:focus { border-color: #10B981; }
#clicks { margin-left: 15dp; }
</style>
</head>
<body>
<h1>RmlUi test</h1>
<p>Drawn by RmlUi inside the game. Click the button and type in the box.</p>
<div class="track"><div class="bar"/></div>
<button id="press">Press</button><span id="clicks">0 clicks</span>
<input id="typing" class="text" type="text" value=""/>
</body>
</rml>)";

class TestClicks final : public Rml::EventListener
{
public:
	void ProcessEvent(Rml::Event& event) override
	{
		++m_count;
		Rml::Element* const label = event.GetTargetElement()->GetOwnerDocument()->GetElementById("clicks");

		if (label != nullptr)
			label->SetInnerRML(std::to_string(m_count) + " clicks");
	}

private:
	int m_count = 0;
};

class RmlFile final : public Rml::FileInterface
{
public:
	Rml::FileHandle Open(const Rml::String& path) override
	{
		const std::string resolved = AddonPaths::FromRmlUrl(GetModRootPath(), path);
		FILE* file = nullptr;

		if (fopen_s(&file, resolved.c_str(), "rb") != 0 || file == nullptr)
			return 0;

		return reinterpret_cast<Rml::FileHandle>(file);
	}

	void Close(Rml::FileHandle handle) override
	{
		if (handle != 0)
			fclose(reinterpret_cast<FILE*>(handle));
	}

	size_t Read(void* buffer, size_t size, Rml::FileHandle handle) override
	{
		if (handle == 0)
			return 0;

		return fread(buffer, 1, size, reinterpret_cast<FILE*>(handle));
	}

	bool Seek(Rml::FileHandle handle, long offset, int origin) override
	{
		return handle != 0 && fseek(reinterpret_cast<FILE*>(handle), offset, origin) == 0;
	}

	size_t Tell(Rml::FileHandle handle) override
	{
		if (handle == 0)
			return 0;

		const long pos = ftell(reinterpret_cast<FILE*>(handle));
		return pos >= 0 ? static_cast<size_t>(pos) : 0;
	}
};

RmlRenderD3D9 g_render;
RmlSystem g_system;
RmlFile g_file;
TestClicks g_testClicks;
Rml::Context* g_context = nullptr;
Rml::ElementDocument* g_test = nullptr;
std::vector<std::vector<Rml::byte>> g_fonts;
bool g_started = false;
bool g_failed = false;
bool g_mouseAway = true;
char g_status[192] = "not started: nothing is shown, so it costs nothing";

double g_costs[kCostWindow] = {};
double g_costSum = 0.0;
double g_lastMs = 0.0;
int g_costCount = 0;
int g_costNext = 0;
double g_ticksPerMs = 0.0;

void Fail(const char* reason)
{
	g_failed = true;
	snprintf(g_status, sizeof(g_status), "could not start: %s", reason);
	LOG_WARN("[RmlUi] %s", g_status);
}

bool BackBufferSize(int& width, int& height)
{
	const D3DPRESENT_PARAMETERS& present = DeviceHooks::GetPresentParameters();

	if (present.BackBufferWidth == 0 || present.BackBufferHeight == 0)
		return false;

	width = static_cast<int>(present.BackBufferWidth);
	height = static_cast<int>(present.BackBufferHeight);
	return true;
}

bool LoadFontFile(const std::string& path, const char* family, bool fallback)
{
	std::ifstream file(path, std::ios::binary);

	if (path.empty() || !file)
		return false;

	std::vector<Rml::byte> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

	if (bytes.empty())
		return false;

	g_fonts.push_back(std::move(bytes));
	const std::vector<Rml::byte>& kept = g_fonts.back();
	const Rml::Span<const Rml::byte> data(kept.data(), kept.size());
	return Rml::LoadFontFace(data, family, Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, fallback);
}

void FitContext(int width, int height)
{
	const Rml::Vector2i size(width, height);

	if (g_context->GetDimensions() != size)
		g_context->SetDimensions(size);

	const float ratio = RmlConvert::DensityRatio(height);

	if (g_context->GetDensityIndependentPixelRatio() != ratio)
		g_context->SetDensityIndependentPixelRatio(ratio);
}

bool Start()
{
	if (g_started)
		return true;

	if (g_failed)
		return false;

	Rml::SetRenderInterface(&g_render);
	Rml::SetSystemInterface(&g_system);
	Rml::SetFileInterface(&g_file);

	if (!Rml::Initialise())
	{
		Fail("Rml::Initialise failed");
		return false;
	}

	if (!LoadFontFile(OverlayFont::FacePath(), kFontFamily, true))
		LOG_WARN("[RmlUi] no font could be loaded, so text will not show");

	int width = kFallbackWidth;
	int height = kFallbackHeight;
	BackBufferSize(width, height);

	g_context = Rml::CreateContext(kContextName, Rml::Vector2i(width, height), nullptr, RmlInput::TextInput());

	if (g_context == nullptr)
	{
		Fail("the context could not be created");
		return false;
	}

	FitContext(width, height);

	LARGE_INTEGER frequency = {};
	QueryPerformanceFrequency(&frequency);
	g_ticksPerMs = static_cast<double>(frequency.QuadPart) / 1000.0;

	g_started = true;
	snprintf(g_status, sizeof(g_status), "running at %dx%d", width, height);
	LOG("[RmlUi] %s", g_status);
	return true;
}

template <typename Test>
bool AnyVisibleDocument(Test test)
{
	if (!g_started)
		return false;

	const int count = g_context->GetNumDocuments();

	for (int i = 0; i < count; ++i)
	{
		const Rml::ElementDocument* const document = g_context->GetDocument(i);

		if (document->IsVisible() && test(document))
			return true;
	}

	return false;
}

void RecordCost(double ms)
{
	g_lastMs = ms;

	if (g_costCount == kCostWindow)
		g_costSum -= g_costs[g_costNext];
	else
		++g_costCount;

	g_costs[g_costNext] = ms;
	g_costSum += ms;
	g_costNext = (g_costNext + 1) % kCostWindow;
}

void ResetCost()
{
	g_costSum = 0.0;
	g_lastMs = 0.0;
	g_costCount = 0;
	g_costNext = 0;
}

Rml::Element* TextFocus()
{
	Rml::Element* const focus = g_context->GetFocusElement();

	if (focus == nullptr || !RmlFocus::TakesText(focus->GetTagName(), focus->GetAttribute<Rml::String>("type", "")))
		return nullptr;

	return focus;
}

void ReleaseTextFocus()
{
	if (Rml::Element* const focus = TextFocus())
		focus->Blur();
}

void LeaveWithMouse()
{
	if (g_mouseAway)
		return;

	g_context->ProcessMouseLeave();
	g_mouseAway = true;
}

// RmlUi is not thread-safe: window messages arrive on the pump thread while the game thread edits
// documents (a mouse move during set_rml crashed in AddChildrenToStackingContext). The pump thread
// only queues them and answers from the last game-thread pass; OnRender replays them before Update.
constexpr size_t kMaxQueuedMessages = 512;

enum class QueuedKind : uint8_t
{
	Window,
	Leave,
	ReleaseText,
};

struct QueuedMessage
{
	QueuedKind kind;
	HWND window;
	UINT message;
	WPARAM wParam;
	LPARAM lParam;
};

std::mutex g_queueMutex;
std::vector<QueuedMessage> g_queue;
std::vector<QueuedMessage> g_draining;
std::atomic<bool> g_cachedWantsInput{ false };
std::atomic<bool> g_cachedWantsText{ false };
std::atomic<bool> g_cachedOverDocument{ false };

void Queue(QueuedKind kind, HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	std::lock_guard<std::mutex> lock(g_queueMutex);

	if (kind == QueuedKind::Window && message == WM_MOUSEMOVE && !g_queue.empty() &&
		g_queue.back().kind == QueuedKind::Window && g_queue.back().message == WM_MOUSEMOVE)
	{
		g_queue.back() = { kind, window, message, wParam, lParam };
		return;
	}

	if (g_queue.size() >= kMaxQueuedMessages)
		g_queue.erase(g_queue.begin());

	g_queue.push_back({ kind, window, message, wParam, lParam });
}

void DrainQueue()
{
	{
		std::lock_guard<std::mutex> lock(g_queueMutex);
		g_draining.swap(g_queue);
	}

	for (const QueuedMessage& queued : g_draining)
	{
		if (queued.kind == QueuedKind::Leave)
		{
			LeaveWithMouse();
			continue;
		}

		if (queued.kind == QueuedKind::ReleaseText)
		{
			ReleaseTextFocus();
			continue;
		}

		if (WindowMessages::IsMouseMessage(queued.message) || queued.message == WM_MOUSELEAVE)
			g_mouseAway = queued.message == WM_MOUSELEAVE;

		RmlInput::Forward(g_context, queued.window, queued.message, queued.wParam, queued.lParam);
	}

	g_draining.clear();
}

void RefreshCachedState()
{
	const bool wants = g_context != nullptr && RmlHost::WantsInput();
	g_cachedWantsText.store(wants && TextFocus() != nullptr, std::memory_order_relaxed);
	g_cachedOverDocument.store(wants && g_context->IsMouseInteracting(), std::memory_order_relaxed);
	g_cachedWantsInput.store(wants, std::memory_order_release);
}

}

void RmlHost::OnRender(IDirect3DDevice9* device)
{
	if (g_context != nullptr)
		DrainQueue();

	if (!AnyVisibleDocument([](const Rml::ElementDocument*) { return true; }))
	{
		RefreshCachedState();
		return;
	}

	int width = 0;
	int height = 0;

	if (device == nullptr || !BackBufferSize(width, height))
	{
		RefreshCachedState();
		return;
	}

	LARGE_INTEGER begin = {};
	QueryPerformanceCounter(&begin);

	FitContext(width, height);
	g_context->Update();

	if (Overlay12::IsRecording())
	{
		if (g_render.BeginFrame(device, width, height))
		{
			g_context->Render();
			g_render.EndFrame();
		}
	}
	else if (SUCCEEDED(device->BeginScene()))
	{
		if (g_render.BeginFrame(device, width, height))
		{
			g_context->Render();
			g_render.EndFrame();
		}

		device->EndScene();
	}

	RefreshCachedState();

	LARGE_INTEGER end = {};
	QueryPerformanceCounter(&end);
	RecordCost(static_cast<double>(end.QuadPart - begin.QuadPart) / g_ticksPerMs);
}

void RmlHost::OnDeviceLost()
{
	if (g_started)
		Rml::ReleaseTextures(&g_render);
}

void RmlHost::Shutdown()
{
	g_cachedWantsInput.store(false, std::memory_order_release);
	g_cachedWantsText.store(false, std::memory_order_relaxed);
	g_cachedOverDocument.store(false, std::memory_order_relaxed);

	{
		std::lock_guard<std::mutex> lock(g_queueMutex);
		g_queue.clear();
	}
	g_draining.clear();

	if (!g_started)
		return;

	g_test = nullptr;
	g_context = nullptr;
	Rml::Shutdown();
	g_started = false;
}

bool RmlHost::WantsInput()
{
	return AnyVisibleDocument([](const Rml::ElementDocument* document) { return IsInteractive(document); });
}

bool RmlHost::WantsTextInput()
{
	return WantsInput() && TextFocus() != nullptr;
}

bool RmlHost::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM backBufferLParam, bool overlayHasMouse)
{
	const bool mouse = WindowMessages::IsMouseMessage(message) || message == WM_MOUSELEAVE;

	if (!mouse && !WindowMessages::IsKeyboardMessage(message))
		return false;

	if (!g_cachedWantsInput.load(std::memory_order_acquire))
		return false;

	if (mouse && overlayHasMouse)
	{
		Queue(QueuedKind::Leave, window, 0, 0, 0);

		if (WindowMessages::IsButtonDown(message))
			Queue(QueuedKind::ReleaseText, window, 0, 0, 0);

		return false;
	}

	if (message == WM_KEYDOWN && wParam == VK_ESCAPE && g_cachedWantsText.load(std::memory_order_relaxed))
	{
		Queue(QueuedKind::ReleaseText, window, 0, 0, 0);
		return true;
	}

	Queue(QueuedKind::Window, window, message, wParam, backBufferLParam);

	if (!mouse)
		return g_cachedWantsText.load(std::memory_order_relaxed);

	const bool overDocument = g_cachedOverDocument.load(std::memory_order_relaxed);

	if (!overDocument && WindowMessages::IsButtonDown(message))
		Queue(QueuedKind::ReleaseText, window, 0, 0, 0);

	return overDocument;
}

Rml::Context* RmlHost::Context()
{
	return Start() ? g_context : nullptr;
}

bool RmlHost::LoadFont(const std::string& path, const std::string& family, bool fallback)
{
	if (!Start())
		return false;

	if (family.empty())
		return Rml::LoadFontFace(path, fallback);

	return LoadFontFile(path, family.c_str(), fallback);
}

void RmlHost::SetInteractive(Rml::ElementDocument* document, bool interactive)
{
	if (document == nullptr)
		return;

	if (interactive)
	{
		document->SetAttribute(kInputAttribute, true);
		return;
	}

	document->RemoveAttribute(kInputAttribute);
}

bool RmlHost::IsInteractive(const Rml::ElementDocument* document)
{
	return document != nullptr && document->HasAttribute(kInputAttribute);
}

void RmlHost::SetTestVisible(bool visible)
{
	if (visible == IsTestVisible())
		return;

	if (!visible)
	{
		g_test->Hide();
		ResetCost();
		return;
	}

	if (!Start())
		return;

	if (g_test == nullptr)
	{
		g_test = g_context->LoadDocumentFromMemory(kTestDocument, "[uni2-im rmlui test]");

		if (g_test == nullptr)
		{
			snprintf(g_status, sizeof(g_status), "the test document could not be loaded");
			return;
		}

		SetInteractive(g_test, true);

		if (Rml::Element* const button = g_test->GetElementById("press"))
			button->AddEventListener(Rml::EventId::Click, &g_testClicks);
	}

	ResetCost();
	g_test->Show();
}

bool RmlHost::IsTestVisible()
{
	return g_test != nullptr && g_test->IsVisible();
}

const char* RmlHost::StatusText()
{
	return g_status;
}

RmlHost::Cost RmlHost::FrameCost()
{
	Cost cost;
	cost.lastMs = g_lastMs;
	cost.samples = g_costCount;
	cost.averageMs = g_costCount > 0 ? g_costSum / g_costCount : 0.0;
	return cost;
}
