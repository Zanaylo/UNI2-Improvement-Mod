#include "Addons/LuaHost.h"

#include "Addons/AddonPaths.h"
#include "Addons/AddonSettings.h"
#include "Addons/LuaAuthTickets.h"
#include "Addons/LuaRml.h"
#include "Addons/LuaSockets.h"
#include "Core/Config/IniStore.h"
#include "Core/Config/Settings.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/logger.h"
#include "Game/Missions/Missions.h"
#include "Game/Engine/SceneWatch.h"
#include "Overlay/Framework/DropRouter.h"
#include "Overlay/Widgets/Cards.h"
#include "Overlay/Widgets/UiScale.h"
#include "Overlay/Widgets/UiText.h"
#include "Training/Combo/ComboRunner.h"
#include "Training/Dummy/PlayerControl.h"

#include <Windows.h>
#include <imgui.h>

#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace {

constexpr char kInstanceKey[] = "uni2_addon_instance";
constexpr char kMissingPosSentinel[] = "\x01__UNI2_UNSET__\x01";

bool ReadSavedInt(const char* section, const char* key, const std::string& iniPath, int& outValue)
{
	char buffer[64] = {};
	Ini::GetString(section, key, kMissingPosSentinel, buffer, sizeof(buffer), iniPath.c_str());

	if (strcmp(buffer, kMissingPosSentinel) == 0 || buffer[0] == '\0')
		return false;

	char* end = nullptr;
	const long parsed = strtol(buffer, &end, 10);

	if (end == buffer || *end != '\0')
		return false;

	outValue = static_cast<int>(parsed);
	return true;
}

void LoadWindowPosition(const std::string& addonId, LuaHost::AddonWindow& window)
{
	if (window.posLoaded)
		return;

	window.posLoaded = true;
	const std::string section = AddonSettings::SectionName(addonId);
	const std::string keyX = "Window." + window.id + ".X";
	const std::string keyY = "Window." + window.id + ".Y";
	const std::string iniPath = Settings::GetIniPath();

	int x = 0;
	int y = 0;

	if (!ReadSavedInt(section.c_str(), keyX.c_str(), iniPath, x) ||
		!ReadSavedInt(section.c_str(), keyY.c_str(), iniPath, y))
	{
		return;
	}

	window.posX = static_cast<float>(x);
	window.posY = static_cast<float>(y);
	window.persistedPosX = x;
	window.persistedPosY = y;
	window.hasSavedPos = true;
	window.hasPersistedPos = true;
}

void SaveWindowPosition(const std::string& addonId, LuaHost::AddonWindow& window)
{
	if (!window.hasSavedPos)
		return;

	const int x = static_cast<int>(std::lround(window.posX));
	const int y = static_cast<int>(std::lround(window.posY));

	if (window.hasPersistedPos && window.persistedPosX == x && window.persistedPosY == y)
		return;

	const std::string section = AddonSettings::SectionName(addonId);
	const std::string keyX = "Window." + window.id + ".X";
	const std::string keyY = "Window." + window.id + ".Y";

	Settings::SaveInt(section.c_str(), keyX.c_str(), x);
	Settings::SaveInt(section.c_str(), keyY.c_str(), y);
	window.persistedPosX = x;
	window.persistedPosY = y;
	window.hasPersistedPos = true;
}

float ClampWindowCoord(float value, float displayExtent, float windowExtent)
{
	if (displayExtent <= 64.0f)
		return value;

	const float maxCoord = displayExtent > windowExtent ? (displayExtent - windowExtent) : 0.0f;

	if (value < 0.0f)
		return 0.0f;

	if (value > maxCoord)
		return maxCoord;

	return value;
}

constexpr size_t kMaxPendingHttp = 64;

struct HttpJob
{
	uint64_t instanceId = 0;
	HttpRequest::Request request;
	int callbackRef = LUA_NOREF;
};

struct HttpResult
{
	uint64_t instanceId = 0;
	int callbackRef = LUA_NOREF;
	bool sent = false;
	HttpRequest::Response response;
	std::string error;
};

std::vector<std::unique_ptr<LuaHost::Instance>> g_instances;
uint64_t g_nextInstanceId = 1;
std::recursive_mutex g_vmMutex;
uint32_t g_lastScene = 0;
bool g_hasLastScene = false;

std::mutex g_httpMutex;
std::condition_variable g_httpWake;
std::deque<HttpJob> g_httpPending;
std::deque<HttpResult> g_httpCompleted;
bool g_httpStarted = false;
bool g_httpStop = false;

constexpr DWORD kBackgroundPollMs = 200;
constexpr uint64_t kBackgroundStallMs = 300;

std::atomic<uint64_t> g_lastFrameTick{ 0 };
std::mutex g_bgMutex;
std::condition_variable g_bgWake;
bool g_bgStarted = false;
bool g_bgStop = false;

void DrainHttpResults();
void CallNoArgs(LuaHost::Instance& instance, int ref, const char* context);

bool HasBackgroundCallbacks()
{
	for (const std::unique_ptr<LuaHost::Instance>& instance : g_instances)
	{
		if (!instance->backgroundTickCallbacks.empty())
			return true;
	}

	return false;
}

void BackgroundPumpWorker()
{
	for (;;)
	{
		{
			std::unique_lock<std::mutex> lock(g_bgMutex);
			g_bgWake.wait_for(lock, std::chrono::milliseconds(kBackgroundPollMs),
				[] { return g_bgStop; });

			if (g_bgStop)
				return;
		}

		const uint64_t lastFrame = g_lastFrameTick.load(std::memory_order_acquire);
		const uint64_t now = GetTickCount64();

		if (lastFrame == 0 || now <= lastFrame || now - lastFrame < kBackgroundStallMs)
			continue;

		std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

		{
			std::lock_guard<std::mutex> lock(g_bgMutex);

			if (g_bgStop)
				return;
		}

		if (g_instances.empty() || (!LuaSockets::HasActive() && !HasBackgroundCallbacks()))
			continue;

		DrainHttpResults();
		LuaSockets::Deliver();

		for (std::unique_ptr<LuaHost::Instance>& instance : g_instances)
		{
			for (int ref : instance->backgroundTickCallbacks)
				CallNoArgs(*instance, ref, "background_tick");
		}
	}
}

void HttpWorker()
{
	for (;;)
	{
		HttpJob job;

		{
			std::unique_lock<std::mutex> lock(g_httpMutex);
			g_httpWake.wait(lock, [] { return g_httpStop || !g_httpPending.empty(); });

			if (g_httpStop)
				return;

			job = std::move(g_httpPending.front());
			g_httpPending.pop_front();
		}

		HttpResult result;
		result.instanceId = job.instanceId;
		result.callbackRef = job.callbackRef;
		result.sent = HttpRequest::Send(job.request, result.response, result.error);

		std::lock_guard<std::mutex> lock(g_httpMutex);
		g_httpCompleted.push_back(std::move(result));
	}
}

void EnsureHttpWorker()
{
	if (g_httpStarted)
		return;

	g_httpStarted = true;
	g_httpStop = false;
	std::thread(HttpWorker).detach();
}

std::string DropConsumerId(const LuaHost::Instance& instance)
{
	return "addon:" + instance.id;
}

bool HasOpenWindow(const LuaHost::Instance& instance)
{
	for (const LuaHost::AddonWindow& window : instance.windows)
	{
		if (window.open)
			return true;
	}

	return false;
}

LuaHost::Instance* FindInstance(uint64_t instanceId)
{
	for (const std::unique_ptr<LuaHost::Instance>& instance : g_instances)
	{
		if (instance->instanceId == instanceId)
			return instance.get();
	}

	return nullptr;
}

void CallNoArgs(LuaHost::Instance& instance, int ref, const char* context)
{
	if (instance.state == nullptr || ref == LUA_NOREF)
		return;

	lua_rawgeti(instance.state, LUA_REGISTRYINDEX, ref);

	if (lua_pcall(instance.state, 0, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(instance.state, -1);
		LOG_ERROR("Addon %s (%s): %s", instance.id.c_str(), context, message != nullptr ? message : "error");
		lua_pop(instance.state, 1);
	}
}

void CallOneInt(LuaHost::Instance& instance, int ref, lua_Integer arg, const char* context)
{
	if (instance.state == nullptr || ref == LUA_NOREF)
		return;

	lua_rawgeti(instance.state, LUA_REGISTRYINDEX, ref);
	lua_pushinteger(instance.state, arg);

	if (lua_pcall(instance.state, 1, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(instance.state, -1);
		LOG_ERROR("Addon %s (%s): %s", instance.id.c_str(), context, message != nullptr ? message : "error");
		lua_pop(instance.state, 1);
	}
}

void CallTwoInts(LuaHost::Instance& instance, int ref, lua_Integer first, lua_Integer second, const char* context)
{
	if (instance.state == nullptr || ref == LUA_NOREF)
		return;

	lua_rawgeti(instance.state, LUA_REGISTRYINDEX, ref);
	lua_pushinteger(instance.state, first);
	lua_pushinteger(instance.state, second);

	if (lua_pcall(instance.state, 2, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(instance.state, -1);
		LOG_ERROR("Addon %s (%s): %s", instance.id.c_str(), context, message != nullptr ? message : "error");
		lua_pop(instance.state, 1);
	}
}

void DrainHttpResults()
{
	std::deque<HttpResult> ready;

	{
		std::lock_guard<std::mutex> lock(g_httpMutex);

		if (g_httpCompleted.empty())
			return;

		ready.swap(g_httpCompleted);
	}

	for (HttpResult& result : ready)
	{
		LuaHost::Instance* const owner = FindInstance(result.instanceId);

		if (owner == nullptr || owner->state == nullptr)
			continue;

		lua_State* const L = owner->state;
		lua_rawgeti(L, LUA_REGISTRYINDEX, result.callbackRef);
		luaL_unref(L, LUA_REGISTRYINDEX, result.callbackRef);

		lua_newtable(L);
		lua_pushboolean(L, result.sent ? 1 : 0);
		lua_setfield(L, -2, "sent");
		lua_pushinteger(L, result.response.status);
		lua_setfield(L, -2, "status");
		lua_pushlstring(L, result.response.body.data(), result.response.body.size());
		lua_setfield(L, -2, "body");
		lua_pushstring(L, result.error.c_str());
		lua_setfield(L, -2, "error");

		if (lua_pcall(L, 1, 0, 0) != LUA_OK)
		{
			const char* const message = lua_tostring(L, -1);
			LOG_ERROR("Addon %s (http): %s", owner->id.c_str(), message != nullptr ? message : "error");
			lua_pop(L, 1);
		}
	}
}

void ConfigurePackagePath(lua_State* L, const std::string& folder)
{
	lua_getglobal(L, "package");

	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return;
	}

	const std::string path = folder + "\\?.lua;" + folder + "\\?\\init.lua";
	lua_pushstring(L, path.c_str());
	lua_setfield(L, -2, "path");

	lua_pushstring(L, "");
	lua_setfield(L, -2, "cpath");

	lua_pop(L, 1);
}

const char* EndingString(GameResults::Ending ending)
{
	switch (ending)
	{
	case GameResults::Ending::Decided:
		return "decided";
	case GameResults::Ending::OpponentLeft:
		return "opponent_left";
	default:
		return "connection_lost";
	}
}

std::string DecimalId(uint64_t value)
{
	char text[32] = {};
	sprintf_s(text, "%llu", static_cast<unsigned long long>(value));
	return text;
}

}

LuaHost::Instance* LuaHost::InstanceOf(lua_State* state)
{
	lua_getfield(state, LUA_REGISTRYINDEX, kInstanceKey);
	auto* const instance = static_cast<Instance*>(lua_touserdata(state, -1));
	lua_pop(state, 1);
	return instance;
}

void LuaHost::EnqueueHttp(Instance* owner, HttpRequest::Request request, int callbackRef)
{
	if (owner == nullptr)
		return;

	std::lock_guard<std::mutex> lock(g_httpMutex);

	if (g_httpPending.size() >= kMaxPendingHttp)
	{
		if (owner->state != nullptr && callbackRef != LUA_NOREF)
			luaL_unref(owner->state, LUA_REGISTRYINDEX, callbackRef);
		return;
	}

	EnsureHttpWorker();
	g_httpPending.push_back({ owner->instanceId, std::move(request), callbackRef });
	g_httpWake.notify_one();
}

void LuaHost::EnsureBackgroundPump()
{
	std::lock_guard<std::mutex> lock(g_bgMutex);

	if (g_bgStarted || g_bgStop)
		return;

	g_bgStarted = true;
	std::thread(BackgroundPumpWorker).detach();
}

bool LuaHost::LoadAddon(const std::string& id, const std::string& name, const std::string& folder,
	const std::string& entryScript, std::string& outError)
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
	lua_State* const L = luaL_newstate();

	if (L == nullptr)
	{
		outError = "could not create Lua state";
		return false;
	}

	luaL_openlibs(L);
	ConfigurePackagePath(L, folder);

	auto instance = std::make_unique<Instance>();
	instance->instanceId = g_nextInstanceId++;
	instance->id = id;
	instance->name = name;
	instance->folder = folder;
	instance->state = L;

	lua_pushlightuserdata(L, instance.get());
	lua_setfield(L, LUA_REGISTRYINDEX, kInstanceKey);

	RegisterCoreBindings(L);
	RegisterUiBindings(L);
	RegisterMediaBindings(L);
	RegisterSocketBindings(L);
	RegisterRmlBindings(L);
	RegisterMissionBindings(L);
	RegisterTrainingBindings(L);

	std::string fullPath;

	if (!AddonPaths::ResolveContained(folder, entryScript, fullPath))
	{
		outError = "entry script path escapes addon folder";
		lua_close(L);
		return false;
	}

	if (luaL_loadfile(L, fullPath.c_str()) != LUA_OK)
	{
		const char* const message = lua_tostring(L, -1);
		outError = message != nullptr ? message : "failed to load script";
		lua_close(L);
		return false;
	}

	if (lua_pcall(L, 0, 0, 0) != LUA_OK)
	{
		const char* const message = lua_tostring(L, -1);
		outError = message != nullptr ? message : "failed to run script";
		lua_close(L);
		Missions::RemoveAddon(id);
		return false;
	}

	g_instances.push_back(std::move(instance));
	return true;
}

void LuaHost::OnFrame()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
	g_lastFrameTick.store(GetTickCount64(), std::memory_order_release);
	DrainHttpResults();
	LuaSockets::Deliver();
	LuaRml::Deliver();
	Missions::OnFrame();

	const uint32_t scene = SceneWatch::Current();
	const bool sceneChanged = g_hasLastScene && scene != g_lastScene;
	const uint32_t previousScene = g_lastScene;
	g_lastScene = scene;
	g_hasLastScene = true;

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		if (sceneChanged)
		{
			for (int ref : instance->sceneChangedCallbacks)
				CallTwoInts(*instance, ref, static_cast<lua_Integer>(previousScene), static_cast<lua_Integer>(scene), "scene_changed");
		}

		for (int ref : instance->frameCallbacks)
			CallNoArgs(*instance, ref, "frame");
	}
}

void LuaHost::OnHud()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (int ref : instance->hudCallbacks)
			CallNoArgs(*instance, ref, "hud");
	}
}

void LuaHost::OnOverlay()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	const float capW = display.x > 64.0f ? display.x * 0.90f : 1280.0f;
	const float capH = display.y > 64.0f ? display.y * 0.90f : 720.0f;
	bool anyOpen = false;

	for (const std::unique_ptr<Instance>& instance : g_instances)
	{
		const bool open = HasOpenWindow(*instance);
		anyOpen = anyOpen || open;

		if (instance->acceptsDrops)
			DropRouter::SetActive(DropConsumerId(*instance), open);
	}

	MediaBeginFrame(anyOpen);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (AddonWindow& window : instance->windows)
		{
			if (!window.open)
			{
				if (window.wasOpen)
				{
					SaveWindowPosition(instance->id, window);
					window.wasOpen = false;
				}
				continue;
			}

			LoadWindowPosition(instance->id, window);

			const float rawMaxW = window.maxWidth > 0.0f ? Ui::Scaled(window.maxWidth) : capW;
			const float rawMaxH = window.maxHeight > 0.0f ? Ui::Scaled(window.maxHeight) : capH;
			const float maxW = rawMaxW < capW ? rawMaxW : capW;
			const float maxH = rawMaxH < capH ? rawMaxH : capH;

			const float rawMinW = Ui::Scaled(window.minWidth);
			const float rawMinH = Ui::Scaled(window.minHeight);
			const float minW = rawMinW < maxW ? rawMinW : maxW;
			const float minH = rawMinH < maxH ? rawMinH : maxH;

			float initW = Ui::Scaled(window.width);
			float initH = Ui::Scaled(window.height);
			if (initW < minW) initW = minW;
			if (initW > maxW) initW = maxW;
			if (initH < minH) initH = minH;
			if (initH > maxH) initH = maxH;

			ImGui::SetNextWindowSize(ImVec2(initW, initH), ImGuiCond_FirstUseEver);
			ImGui::SetNextWindowSizeConstraints(ImVec2(minW, minH), ImVec2(maxW, maxH));

			if (window.hasSavedPos)
			{
				const float x = ClampWindowCoord(window.posX, display.x, minW);
				const float y = ClampWindowCoord(window.posY, display.y, minH);
				ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Appearing);
			}
			else if (display.x > initW && display.y > initH)
			{
				ImGui::SetNextWindowPos(ImVec2((display.x - initW) * 0.5f, (display.y - initH) * 0.5f),
					ImGuiCond_FirstUseEver);
			}

			const std::string label = window.title + "##addon_" + instance->id + "_" + window.id;
			const bool visible = ImGui::Begin(label.c_str(), &window.open);
			const ImVec2 pos = ImGui::GetWindowPos();
			window.posX = pos.x;
			window.posY = pos.y;
			window.hasSavedPos = true;

			if (visible)
				CallNoArgs(*instance, window.drawRef, "ui");

			ImGui::End();

			if (!window.open)
			{
				SaveWindowPosition(instance->id, window);
				window.wasOpen = false;
			}
			else
			{
				window.wasOpen = true;
			}
		}
	}
}

void LuaHost::OnGameStarted()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (int ref : instance->gameStartedCallbacks)
			CallNoArgs(*instance, ref, "game_started");
	}
}

void LuaHost::OnGameEnded(const GameResults::Report& report)
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (int ref : instance->gameEndedCallbacks)
		{
			lua_State* const L = instance->state;
			lua_rawgeti(L, LUA_REGISTRYINDEX, ref);

			lua_newtable(L);
			lua_pushstring(L, EndingString(report.ending));
			lua_setfield(L, -2, "ending");
			lua_pushinteger(L, report.winner);
			lua_setfield(L, -2, "winner");
			lua_pushinteger(L, report.localSide);
			lua_setfield(L, -2, "local_side");

			lua_newtable(L);
			lua_pushstring(L, DecimalId(report.steamId[0]).c_str());
			lua_rawseti(L, -2, 1);
			lua_pushstring(L, DecimalId(report.steamId[1]).c_str());
			lua_rawseti(L, -2, 2);
			lua_setfield(L, -2, "steam_id");

			lua_newtable(L);
			lua_pushinteger(L, report.chara[0]);
			lua_rawseti(L, -2, 1);
			lua_pushinteger(L, report.chara[1]);
			lua_rawseti(L, -2, 2);
			lua_setfield(L, -2, "chara");

			lua_pushlstring(L, reinterpret_cast<const char*>(report.record.data()), report.record.size());
			lua_setfield(L, -2, "record");

			if (lua_pcall(L, 1, 0, 0) != LUA_OK)
			{
				const char* const message = lua_tostring(L, -1);
				LOG_ERROR("Addon %s (game_ended): %s", instance->id.c_str(), message != nullptr ? message : "error");
				lua_pop(L, 1);
			}
		}
	}
}

void LuaHost::OnNetworkMenuOpened(int mode)
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (int ref : instance->networkMenuOpenedCallbacks)
			CallOneInt(*instance, ref, static_cast<lua_Integer>(mode), "network_menu_opened");
	}
}

void LuaHost::OnPlayerMatchResult(uintptr_t root, int result)
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (int ref : instance->playerMatchResultCallbacks)
			CallTwoInts(*instance, ref, static_cast<lua_Integer>(root), static_cast<lua_Integer>(result), "player_match_result");
	}
}

void LuaHost::UnloadAll()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
	g_hasLastScene = false;

	{
		std::lock_guard<std::mutex> lock(g_httpMutex);
		g_httpPending.clear();
		g_httpCompleted.clear();
	}

	LuaSockets::CloseAll();
	LuaRml::CloseAll();
	ComboRunner::Stop();
	KeyboardCapture::SetLuaModalScreen(false);
	PlayerControl::SetPadBlocked(false);
	LuaAuthTickets::CancelAll();
	Missions::Clear();

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (AddonWindow& window : instance->windows)
		{
			if (window.hasSavedPos)
				SaveWindowPosition(instance->id, window);
		}

		for (int ref : instance->shutdownCallbacks)
			CallNoArgs(*instance, ref, "shutdown");

		if (instance->acceptsDrops)
			DropRouter::Unregister(DropConsumerId(*instance));

		if (instance->state != nullptr)
		{
			lua_close(instance->state);
			instance->state = nullptr;
		}
	}

	g_instances.clear();
	MediaRelease();
}

void LuaHost::SetModal(Instance* owner, bool modal)
{
	if (owner == nullptr)
		return;

	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
	owner->modal = modal;

	bool anyModal = false;

	for (const std::unique_ptr<Instance>& instance : g_instances)
	{
		if (instance->modal)
		{
			anyModal = true;
			break;
		}
	}

	KeyboardCapture::SetLuaModalScreen(anyModal);
	PlayerControl::SetPadBlocked(anyModal);
}

void LuaHost::AcceptDrops(Instance* owner, const DropRouting::Consumer& consumer)
{
	if (owner == nullptr)
		return;

	DropRouting::Consumer named = consumer;
	named.id = DropConsumerId(*owner);
	owner->acceptsDrops = true;

	const uint64_t ownerId = owner->instanceId;

	DropRouter::Register(named, [ownerId](const std::vector<std::string>& paths)
	{
		std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);
		Instance* const live = FindInstance(ownerId);

		if (live == nullptr || live->state == nullptr)
			return;

		for (int ref : live->filesDroppedCallbacks)
		{
			lua_rawgeti(live->state, LUA_REGISTRYINDEX, ref);
			lua_createtable(live->state, static_cast<int>(paths.size()), 0);

			for (size_t i = 0; i < paths.size(); ++i)
			{
				lua_pushstring(live->state, paths[i].c_str());
				lua_rawseti(live->state, -2, static_cast<lua_Integer>(i) + 1);
			}

			if (lua_pcall(live->state, 1, 0, 0) != LUA_OK)
			{
				const char* const message = lua_tostring(live->state, -1);
				LOG_ERROR("Addon %s (files_dropped): %s", live->id.c_str(), message != nullptr ? message : "error");
				lua_pop(live->state, 1);
			}
		}
	});
}

void LuaHost::Shutdown()
{
	{
		std::lock_guard<std::mutex> lock(g_bgMutex);
		g_bgStop = true;
	}
	g_bgWake.notify_all();

	{
		std::lock_guard<std::mutex> lock(g_httpMutex);
		g_httpStop = true;
		g_httpPending.clear();
		g_httpCompleted.clear();
	}
	g_httpWake.notify_all();

	UnloadAll();
}

bool LuaHost::AnyWindowOpen()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (const std::unique_ptr<Instance>& instance : g_instances)
	{
		for (const AddonWindow& window : instance->windows)
		{
			if (window.open)
				return true;
		}
	}

	return false;
}

bool LuaHost::WantsHud()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (const std::unique_ptr<Instance>& instance : g_instances)
	{
		if (!instance->hudCallbacks.empty())
			return true;
	}

	return false;
}

void LuaHost::DrawLauncherCards()
{
	std::lock_guard<std::recursive_mutex> vmLock(g_vmMutex);

	for (std::unique_ptr<Instance>& instance : g_instances)
	{
		for (AddonWindow& window : instance->windows)
		{
			const std::string cardId = "##addon_" + instance->id + "_" + window.id;
			const Cards::Scope card(cardId.c_str());

			if (!card)
				continue;

			if (Cards::TitleWithToggle(window.title.c_str(), window.open))
				window.open = !window.open;

			if (!window.summary.empty())
				UiText::Muted("%s", window.summary.c_str());
		}
	}
}
