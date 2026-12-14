#pragma once

#include "Network/GameResults.h"
#include "Overlay/Framework/DropRouting.h"
#include "Web/HttpRequest.h"

#include <lua.hpp>

#include <string>
#include <vector>

namespace LuaHost
{
	struct AddonWindow
	{
		std::string id;
		std::string title;
		std::string summary;
		float width = 420.0f;
		float height = 360.0f;
		float minWidth = 280.0f;
		float minHeight = 200.0f;
		float maxWidth = 0.0f;
		float maxHeight = 0.0f;
		bool open = false;
		bool wasOpen = false;
		bool posLoaded = false;
		bool hasSavedPos = false;
		bool hasPersistedPos = false;
		float posX = 0.0f;
		float posY = 0.0f;
		int persistedPosX = 0;
		int persistedPosY = 0;
		int drawRef = LUA_NOREF;
	};

	struct Instance
	{
		uint64_t instanceId = 0;
		std::string id;
		std::string name;
		std::string folder;
		lua_State* state = nullptr;
		std::vector<int> frameCallbacks;
		std::vector<int> backgroundTickCallbacks;
		std::vector<int> hudCallbacks;
		std::vector<int> gameStartedCallbacks;
		std::vector<int> gameEndedCallbacks;
		std::vector<int> sceneChangedCallbacks;
		std::vector<int> networkMenuOpenedCallbacks;
		std::vector<int> playerMatchResultCallbacks;
		std::vector<int> shutdownCallbacks;
		std::vector<int> filesDroppedCallbacks;
		bool acceptsDrops = false;
		bool modal = false;
		std::vector<AddonWindow> windows;
	};

	bool LoadAddon(const std::string& id, const std::string& name, const std::string& folder,
		const std::string& entryScript, std::string& outError);

	void OnFrame();
	void OnHud();
	void OnOverlay();
	void OnGameStarted();
	void OnGameEnded(const GameResults::Report& report);
	void OnNetworkMenuOpened(int mode);
	void OnPlayerMatchResult(uintptr_t root, int result);
	void UnloadAll();
	void Shutdown();

	bool AnyWindowOpen();
	bool WantsHud();
	void DrawLauncherCards();

	Instance* InstanceOf(lua_State* state);
	void SetModal(Instance* owner, bool modal);
	void EnqueueHttp(Instance* owner, HttpRequest::Request request, int callbackRef);
	void EnsureBackgroundPump();

	void RegisterCoreBindings(lua_State* state);
	void RegisterUiBindings(lua_State* state);
	void RegisterMediaBindings(lua_State* state);
	void RegisterSocketBindings(lua_State* state);
	void RegisterRmlBindings(lua_State* state);
	void RegisterMissionBindings(lua_State* state);
	void RegisterTrainingBindings(lua_State* state);

	void AcceptDrops(Instance* owner, const DropRouting::Consumer& consumer);
	void MediaBeginFrame(bool anyWindowOpen);
	void MediaRelease();
}
