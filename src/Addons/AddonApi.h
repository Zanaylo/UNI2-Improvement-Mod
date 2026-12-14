#pragma once

#include <cstddef>
#include <cstdint>

#define UNI2_ADDON_API_VERSION 7u
#define UNI2_ADDON_INIT_EXPORT "UNI2_AddonInit"
#define UNI2_ADDON_SHUTDOWN_EXPORT "UNI2_AddonShutdown"

extern "C" {

enum Uni2AddonLogLevel
{
	UNI2_LOG_INFO = 0,
	UNI2_LOG_WARN = 1,
	UNI2_LOG_ERROR = 2,
	UNI2_LOG_DEBUG = 3
};

enum Uni2AddonToastKind
{
	UNI2_TOAST_INFO = 0,
	UNI2_TOAST_SUCCESS = 1,
	UNI2_TOAST_WARNING = 2,
	UNI2_TOAST_ERROR = 3
};

enum Uni2GameEnding
{
	UNI2_ENDING_DECIDED = 0,
	UNI2_ENDING_OPPONENT_LEFT = 1,
	UNI2_ENDING_CONNECTION_LOST = 2
};

struct Uni2GameResult
{
	int ending;
	int winner;
	int localSide;
	uint64_t steamId[2];
	int chara[2];
	const uint8_t* record;
	size_t recordSize;
};

struct Uni2NetSessionStatus
{
	uint64_t peerSteamId;
	uint32_t peerState;
	int32_t players;
	int32_t spectators;
	int32_t pingMs;
	int32_t kbpsSent;
	int32_t pendingOutput;
	int32_t localFramesBehind;
	int32_t remoteFramesBehind;
	bool synchronizing;
	bool isSpectator;
};

enum Uni2TextAlign
{
	UNI2_TEXT_LEFT = 0,
	UNI2_TEXT_CENTRE = 1,
	UNI2_TEXT_RIGHT = 2
};

#define UNI2_GAME_FONT_CURRENT (-1)

enum Uni2SpectateState
{
	UNI2_SPECTATE_IDLE = 0,
	UNI2_SPECTATE_ASKING = 1,
	UNI2_SPECTATE_PENDING = 2,
	UNI2_SPECTATE_WAITING = 3,
	UNI2_SPECTATE_ENTERING = 4,
	UNI2_SPECTATE_WATCHING = 5,
	UNI2_SPECTATE_REFUSED = 6,
	UNI2_SPECTATE_KICKED = 7
};

typedef bool (__stdcall* Uni2QueryNetSessionFn)(uintptr_t sessionPtr, Uni2NetSessionStatus* outStatus, void* user);
typedef int (__stdcall* Uni2GetConfirmedFrameFn)(uintptr_t sessionPtr, void* user);
typedef bool (__stdcall* Uni2ReadConfirmedInputFn)(uintptr_t sessionPtr, int frame, uint8_t* out32, void* user);

struct Uni2AddonHost
{
	uint32_t apiVersion;
	const char* imVersion;
	const char* gameDir;
	const char* modRootDir;

	void (__stdcall* log)(int level, const char* message);
	void* (__stdcall* getD3D9Device)();
	void* (__stdcall* getGameWindow)();
	void* (__stdcall* getImGuiContext)();

	uintptr_t (__stdcall* rvaToAddress)(uintptr_t rva);
	uintptr_t (__stdcall* signatureAddress)(uintptr_t rva);
	bool (__stdcall* readMemory)(void* dst, uintptr_t address, size_t size);
	bool (__stdcall* writeMemory)(uintptr_t address, const void* src, size_t size);

	void (__stdcall* registerFrameCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerOverlayCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerHudCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerWndProcCallback)(
		bool (__stdcall* cb)(void* hwnd, uint32_t msg, uintptr_t wParam, intptr_t lParam, void* user),
		void* user);
	void (__stdcall* registerDeviceCallbacks)(
		void (__stdcall* onLost)(void*),
		void (__stdcall* onReset)(void*),
		void* user);

	void (__stdcall* showToast)(int kind, const char* title, const char* text);
	void (__stdcall* notify)(const char* text);
	bool (__stdcall* addMainMenuButton)(
		const char* id,
		const char* label,
		const char* summary,
		void (__stdcall* onToggle)(void*),
		bool (__stdcall* isOpen)(void*),
		void* user);

	void (__stdcall* registerRenderCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerGameEvents)(
		void (__stdcall* onStarted)(void*),
		void (__stdcall* onEnded)(const Uni2GameResult* result, void*),
		void* user);
	void (__stdcall* setOverlayBlocksInput)(bool block);

	bool (__stdcall* createHook)(void* target, void* detour, void** original, const char* label);
	bool (__stdcall* createApiHook)(const char* moduleName, const char* functionName, void* detour, void** original);
	bool (__stdcall* setHookEnabled)(void* target, bool enabled);

	int (__stdcall* getScene)();
	int (__stdcall* getSceneFrames)();
	bool (__stdcall* isInMatch)();
	bool (__stdcall* isOnline)();
	bool (__stdcall* isSpectating)();
	int (__stdcall* getLocalSide)();
	int (__stdcall* getLoadedCharacter)(int side);
	const char* (__stdcall* getCharacterName)(int charaId);

	uint64_t (__stdcall* getLocalSteamId)();
	void (__stdcall* setRichPresenceNote)(const char* note);
	bool (__stdcall* getReplayFolder)(char* outBuf, size_t outSize);
	bool (__stdcall* saveReplayRecord)(
		const uint8_t* record,
		size_t size,
		const char* note,
		const char* name0,
		const char* name1,
		char* outPath,
		size_t outPathSize);

	bool (__stdcall* configGetString)(
		const char* section,
		const char* key,
		const char* fallback,
		char* outBuf,
		size_t outSize);
	int (__stdcall* configGetInt)(const char* section, const char* key, int fallback);
	void (__stdcall* configSetString)(const char* section, const char* key, const char* value);
	void (__stdcall* configSetInt)(const char* section, const char* key, int value);

	void (__stdcall* registerNetSessionProvider)(Uni2QueryNetSessionFn cb, void* user);
	bool (__stdcall* isSpectatorStoreHeld)();
	void (__stdcall* registerConfirmedInputProvider)(
		Uni2GetConfirmedFrameFn getConfirmed,
		Uni2ReadConfirmedInputFn readInput,
		void* user);

	int (__stdcall* getRawScene)();
	bool (__stdcall* getLobbyMemberData)(uint64_t steamId, const char* key, char* outBuf, size_t outSize);
	void (__stdcall* getNetplaySummary)(
		int* outBackend,
		bool* outSynchronizing,
		int* outPeerState,
		int* outSpectators,
		bool* outInRoom,
		int* outRoomSize);

	void (__stdcall* setSessionBuilder)(bool (__stdcall* cb)(void* holder, void* user), void* user);

	int (__stdcall* getSpectateState)();
	bool (__stdcall* spectateWatch)(uint64_t host);
	void (__stdcall* spectateLeave)(bool toMainMenu);
	bool (__stdcall* getSpectatorsAllowed)();
	void (__stdcall* setSpectatorsAllowed)(bool allowed);
	int (__stdcall* getSpectateNewestFrame)();
	int (__stdcall* getSpectateBufferedFrames)();
	uint64_t (__stdcall* getSpectateUploadBytes)();

	void (__stdcall* setCatchUp)(bool (__stdcall* cb)(void* user), void* user);
	void (__stdcall* setPresentSkip)(bool (__stdcall* cb)(void* user), void* user);

	void (__stdcall* setKeyboardModal)(bool modal);
	bool (__stdcall* isImOverlayOpen)();

	void (__stdcall* registerSteamCallbackFilter)(bool (__stdcall* drop)(int callbackId, const void* data, void* user),
		void* user);

	bool (__stdcall* drawGameText)(int align, int x, int y, const char* text, uint32_t colour, int layer, int font,
		int scale);

	bool (__stdcall* getDisplayTimingInfo)(double* outRefreshHz, int* outRefreshesPerFrame);
	void (__stdcall* setDisplayPhaseOffsetNs)(int64_t offsetNs);
	int (__stdcall* getRoundIndex)();
};

typedef bool (__stdcall* Uni2AddonInitFn)(const Uni2AddonHost* host, const char* addonDir);
typedef void (__stdcall* Uni2AddonShutdownFn)();

}
