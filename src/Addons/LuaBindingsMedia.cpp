#include "Addons/LuaHost.h"

#include "Core/AsyncFileDialog.h"
#include "Core/Formats/Base64.h"
#include "Core/Formats/Deflate.h"
#include "Core/SoundOutput.h"
#include "Core/utils.h"
#include "Game/Audio/AudioFile.h"
#include "Game/Audio/BgmCatalog.h"
#include "Game/Audio/BgmControl.h"
#include "Game/Audio/BgmLibrary.h"
#include "Game/Audio/BgmNames.h"
#include "Game/Audio/BgmThemes.h"
#include "Game/Audio/MusicCovers.h"
#include "Game/Audio/MusicRefresh.h"
#include "Game/Audio/UserMusic.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Files/DataArchive.h"
#include "Overlay/Widgets/ImageCache.h"

#include <imgui.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kDefaultImageSide = 512;
constexpr int kDefaultDropPriority = 30;
constexpr int kTitleBytes = 192;

ImageCache& Images()
{
	static ImageCache cache;
	return cache;
}

bool g_imagesShown = false;

void SetString(lua_State* L, const char* key, const char* value)
{
	lua_pushstring(L, value != nullptr ? value : "");
	lua_setfield(L, -2, key);
}

void SetInt(lua_State* L, const char* key, lua_Integer value)
{
	lua_pushinteger(L, value);
	lua_setfield(L, -2, key);
}

void SetBool(lua_State* L, const char* key, bool value)
{
	lua_pushboolean(L, value ? 1 : 0);
	lua_setfield(L, -2, key);
}

CoverPaths::Kind CoverKind(lua_State* L, int index)
{
	const char* const kind = luaL_checkstring(L, index);
	return strcmp(kind, "soundpack") == 0 ? CoverPaths::Kind::Soundpack : CoverPaths::Kind::Tag;
}

const char* StatusName(UserMusic::Status status)
{
	switch (status)
	{
	case UserMusic::Status_Ready:
		return "ready";
	case UserMusic::Status_Converting:
		return "converting";
	default:
		return "rejected";
	}
}

std::vector<uint8_t> BytesArg(lua_State* L, int index)
{
	size_t length = 0;
	const char* const data = luaL_checklstring(L, index, &length);
	return std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(data),
		reinterpret_cast<const uint8_t*>(data) + length);
}

void PushBytes(lua_State* L, const std::vector<uint8_t>& bytes)
{
	lua_pushlstring(L, reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

int LuaMusicIsReady(lua_State* L)
{
	lua_pushboolean(L, BgmControl::IsHooked() ? 1 : 0);
	return 1;
}

int LuaMusicTracks(lua_State* L)
{
	const int count = BgmCatalog::Count();
	const int current = BgmControl::Current();
	lua_createtable(L, count, 0);
	int written = 0;

	for (int index = 0; index < count; ++index)
	{
		const int id = BgmCatalog::IdAt(index);

		if (!BgmCatalog::IsListed(id))
			continue;

		char title[kTitleBytes] = {};
		BgmNames::Describe(id, title, sizeof(title));

		lua_newtable(L);
		SetInt(L, "id", id);
		SetString(L, "title", title);
		SetString(L, "tag", BgmLibrary::SourceTag(id));
		SetBool(L, "playing", id == current);
		lua_rawseti(L, -2, ++written);
	}

	return 1;
}

int LuaMusicTags(lua_State* L)
{
	const int count = BgmLibrary::TagCount();
	lua_createtable(L, count + 1, 0);
	lua_pushstring(L, BgmLibrary::kVanillaTag);
	lua_rawseti(L, -2, 1);

	for (int i = 0; i < count; ++i)
	{
		lua_pushstring(L, BgmLibrary::TagAt(i));
		lua_rawseti(L, -2, i + 2);
	}

	return 1;
}

int LuaMusicUserTracks(lua_State* L)
{
	const std::vector<UserMusic::Entry> entries = UserMusic::Snapshot();
	lua_createtable(L, static_cast<int>(entries.size()), 0);

	for (size_t i = 0; i < entries.size(); ++i)
	{
		const UserMusic::Entry& entry = entries[i];
		lua_newtable(L);
		SetString(L, "title", entry.title.c_str());
		SetString(L, "folder", entry.pack.c_str());
		SetString(L, "file", entry.fileName.c_str());
		SetString(L, "status", StatusName(entry.status));
		SetString(L, "note", entry.note.c_str());
		lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
	}

	return 1;
}

int LuaMusicSoundpacks(lua_State* L)
{
	const int count = BgmThemes::Count();
	const int active = BgmThemes::ActiveIndex();
	lua_createtable(L, count, 0);

	for (int i = 0; i < count; ++i)
	{
		const BgmThemes::Theme* const theme = BgmThemes::Get(i);

		if (theme == nullptr)
			continue;

		lua_newtable(L);
		SetInt(L, "index", i);
		SetString(L, "id", theme->id);
		SetString(L, "name", theme->name);
		SetString(L, "author", theme->author);
		SetString(L, "notes", theme->notes);
		SetInt(L, "tracks", theme->entryCount);
		SetInt(L, "ready", theme->readyCount);
		SetBool(L, "active", i == active);
		lua_rawseti(L, -2, i + 1);
	}

	return 1;
}

int LuaMusicApplySoundpack(lua_State* L)
{
	lua_pushboolean(L, BgmThemes::Apply(static_cast<int>(luaL_checkinteger(L, 1))) ? 1 : 0);
	return 1;
}

int LuaMusicPlay(lua_State* L)
{
	lua_pushboolean(L, BgmControl::Play(static_cast<int>(luaL_checkinteger(L, 1))) ? 1 : 0);
	return 1;
}

int LuaMusicStop(lua_State*)
{
	BgmControl::Stop();
	return 0;
}

int LuaMusicNowPlaying(lua_State* L)
{
	lua_pushinteger(L, BgmControl::Current());
	lua_pushboolean(L, BgmControl::IsPinned() ? 1 : 0);
	return 2;
}

int LuaMusicImport(lua_State* L)
{
	const char* const path = luaL_checkstring(L, 1);
	const char* const folder = luaL_optstring(L, 2, "My Music");
	char status[224] = {};

	const bool added = UserMusic::Import(path, folder, status, sizeof(status));
	lua_pushboolean(L, added ? 1 : 0);
	lua_pushstring(L, status);
	return 2;
}

int LuaMusicRescan(lua_State*)
{
	MusicRefresh::Rescan();
	return 0;
}

int LuaMusicCover(lua_State* L)
{
	const std::string path = MusicCovers::Find(CoverKind(L, 1), luaL_checkstring(L, 2));

	if (path.empty())
		lua_pushnil(L);
	else
		lua_pushstring(L, path.c_str());

	return 1;
}

int LuaMusicSetCover(lua_State* L)
{
	std::string error;
	const bool set = MusicCovers::Set(CoverKind(L, 1), luaL_checkstring(L, 2), luaL_checkstring(L, 3), error);
	lua_pushboolean(L, set ? 1 : 0);
	lua_pushstring(L, error.c_str());
	return 2;
}

int LuaMusicClearCover(lua_State* L)
{
	lua_pushboolean(L, MusicCovers::Clear(CoverKind(L, 1), luaL_checkstring(L, 2)) ? 1 : 0);
	return 1;
}

int LuaImageLoad(lua_State* L)
{
	const char* const path = luaL_checkstring(L, 1);
	const int side = static_cast<int>(luaL_optinteger(L, 2, kDefaultImageSide));
	lua_pushinteger(L, Images().Request(path, side));
	return 1;
}

int LuaImageSize(lua_State* L)
{
	ImTextureID texture = {};
	int width = 0;
	int height = 0;

	if (!Images().Get(static_cast<int>(luaL_checkinteger(L, 1)), texture, width, height))
	{
		lua_pushnil(L);
		return 1;
	}

	lua_pushinteger(L, width);
	lua_pushinteger(L, height);
	return 2;
}

int LuaImageFailed(lua_State* L)
{
	lua_pushboolean(L, Images().Failed(static_cast<int>(luaL_checkinteger(L, 1))) ? 1 : 0);
	return 1;
}

int LuaImageReload(lua_State* L)
{
	Images().Reload(static_cast<int>(luaL_checkinteger(L, 1)));
	return 0;
}

int LuaImageRelease(lua_State* L)
{
	Images().Forget(static_cast<int>(luaL_checkinteger(L, 1)));
	return 0;
}

ImVec2 SizeArgs(lua_State* L, int index)
{
	return ImVec2(static_cast<float>(luaL_checknumber(L, index)), static_cast<float>(luaL_checknumber(L, index + 1)));
}

int LuaUiImage(lua_State* L)
{
	const ImVec2 size = SizeArgs(L, 2);
	ImTextureID texture = {};
	int width = 0;
	int height = 0;

	if (!Images().Get(static_cast<int>(luaL_checkinteger(L, 1)), texture, width, height))
	{
		ImGui::Dummy(size);
		lua_pushboolean(L, 0);
		return 1;
	}

	ImGui::Image(texture, size);
	lua_pushboolean(L, 1);
	return 1;
}

int LuaUiDrawImage(lua_State* L)
{
	const float x1 = static_cast<float>(luaL_checknumber(L, 2));
	const float y1 = static_cast<float>(luaL_checknumber(L, 3));
	const float x2 = static_cast<float>(luaL_checknumber(L, 4));
	const float y2 = static_cast<float>(luaL_checknumber(L, 5));
	ImTextureID texture = {};
	int width = 0;
	int height = 0;

	if (!Images().Get(static_cast<int>(luaL_checkinteger(L, 1)), texture, width, height))
	{
		lua_pushboolean(L, 0);
		return 1;
	}

	ImGui::GetWindowDrawList()->AddImage(texture, ImVec2(x1, y1), ImVec2(x2, y2));
	lua_pushboolean(L, 1);
	return 1;
}

int LuaUiImageButton(lua_State* L)
{
	const char* const id = luaL_checkstring(L, 1);
	const ImVec2 size = SizeArgs(L, 3);
	ImTextureID texture = {};
	int width = 0;
	int height = 0;

	if (!Images().Get(static_cast<int>(luaL_optinteger(L, 2, 0)), texture, width, height))
	{
		lua_pushboolean(L, ImGui::Button(id, size) ? 1 : 0);
		return 1;
	}

	lua_pushboolean(L, ImGui::ImageButton(id, texture, size) ? 1 : 0);
	return 1;
}

int LuaUiSelectable(lua_State* L)
{
	const char* const label = luaL_checkstring(L, 1);
	const bool selected = lua_toboolean(L, 2) != 0;
	const ImVec2 size(static_cast<float>(luaL_optnumber(L, 3, 0.0)), static_cast<float>(luaL_optnumber(L, 4, 0.0)));
	lua_pushboolean(L, ImGui::Selectable(label, selected, 0, size) ? 1 : 0);
	return 1;
}

int LuaUiProgressBar(lua_State* L)
{
	const float fraction = static_cast<float>(luaL_checknumber(L, 1));
	const float width = static_cast<float>(luaL_optnumber(L, 2, -1.0));
	const char* const overlay = luaL_optstring(L, 3, nullptr);
	ImGui::ProgressBar(fraction, ImVec2(width, 0.0f), overlay);
	return 0;
}

int LuaUiGetClipboard(lua_State* L)
{
	const char* const text = ImGui::GetClipboardText();
	lua_pushstring(L, text != nullptr ? text : "");
	return 1;
}

int LuaUiBeginChild(lua_State* L)
{
	const char* const id = luaL_checkstring(L, 1);
	const ImVec2 size(static_cast<float>(luaL_optnumber(L, 2, 0.0)), static_cast<float>(luaL_optnumber(L, 3, 0.0)));
	const ImGuiChildFlags flags = lua_toboolean(L, 4) != 0 ? ImGuiChildFlags_Borders : ImGuiChildFlags_None;
	lua_pushboolean(L, ImGui::BeginChild(id, size, flags) ? 1 : 0);
	return 1;
}

int LuaUiEndChild(lua_State*)
{
	ImGui::EndChild();
	return 0;
}

int LuaUiPushId(lua_State* L)
{
	ImGui::PushID(luaL_checkstring(L, 1));
	return 0;
}

int LuaUiPopId(lua_State*)
{
	ImGui::PopID();
	return 0;
}

int LuaUiBeginGroup(lua_State*)
{
	ImGui::BeginGroup();
	return 0;
}

int LuaUiEndGroup(lua_State*)
{
	ImGui::EndGroup();
	return 0;
}

int LuaUiInputTextMultiline(lua_State* L)
{
	const char* const label = luaL_checkstring(L, 1);
	const char* const current = luaL_optstring(L, 2, "");
	const ImVec2 size(static_cast<float>(luaL_optnumber(L, 3, 0.0)), static_cast<float>(luaL_optnumber(L, 4, 0.0)));

	static char buffer[8192] = {};
	strncpy_s(buffer, current, _TRUNCATE);

	const bool changed = ImGui::InputTextMultiline(label, buffer, sizeof(buffer), size);
	lua_pushboolean(L, changed ? 1 : 0);
	lua_pushstring(L, buffer);
	return 2;
}

AsyncFileDialog& Dialog()
{
	static AsyncFileDialog dialog;
	return dialog;
}

std::string& DialogTitle()
{
	static std::string title;
	return title;
}

std::string& DialogFilter()
{
	static std::string filter;
	return filter;
}

std::string BuildFilter(lua_State* L, const char* description, int patternsIndex)
{
	std::string patterns;
	const lua_Integer count = luaL_len(L, patternsIndex);

	for (lua_Integer i = 1; i <= count; ++i)
	{
		lua_rawgeti(L, patternsIndex, i);

		if (lua_isstring(L, -1))
		{
			if (!patterns.empty())
				patterns += ";";

			patterns += "*.";
			patterns += lua_tostring(L, -1);
		}

		lua_pop(L, 1);
	}

	std::string filter = description;
	filter.push_back('\0');
	filter += patterns;
	filter.push_back('\0');
	filter.push_back('\0');
	return filter;
}

int LuaFsOpenFile(lua_State* L)
{
	const char* const title = luaL_checkstring(L, 1);
	const char* const description = luaL_checkstring(L, 2);
	luaL_checktype(L, 3, LUA_TTABLE);

	if (Dialog().IsRunning())
	{
		lua_pushboolean(L, 0);
		return 1;
	}

	DialogTitle() = title;
	DialogFilter() = BuildFilter(L, description, 3);
	Dialog().BeginOpen(DialogTitle().c_str(), DialogFilter().c_str());
	lua_pushboolean(L, 1);
	return 1;
}

int LuaFsTakeFile(lua_State* L)
{
	std::string picked;

	if (!Dialog().TakeResult(picked) || picked.empty())
	{
		lua_pushnil(L);
		return 1;
	}

	lua_pushstring(L, picked.c_str());
	return 1;
}

int LuaDropAccept(lua_State* L)
{
	luaL_checktype(L, 1, LUA_TTABLE);

	DropRouting::Consumer consumer;
	consumer.takesFolders = lua_toboolean(L, 2) != 0;
	consumer.priority = static_cast<int>(luaL_optinteger(L, 3, kDefaultDropPriority));

	const lua_Integer count = luaL_len(L, 1);

	for (lua_Integer i = 1; i <= count; ++i)
	{
		lua_rawgeti(L, 1, i);

		if (lua_isstring(L, -1))
			consumer.extensions.push_back(lua_tostring(L, -1));

		lua_pop(L, 1);
	}

	LuaHost::AcceptDrops(LuaHost::InstanceOf(L), consumer);
	return 0;
}

int LuaCodecBase64Encode(lua_State* L)
{
	lua_pushstring(L, Base64::Encode(BytesArg(L, 1)).c_str());
	return 1;
}

int LuaCodecBase64Decode(lua_State* L)
{
	std::vector<uint8_t> out;

	if (!Base64::Decode(luaL_checkstring(L, 1), out))
	{
		lua_pushnil(L);
		return 1;
	}

	PushBytes(L, out);
	return 1;
}

int LuaCodecDeflate(lua_State* L)
{
	const std::vector<uint8_t> source = BytesArg(L, 1);
	std::vector<uint8_t> out;

	if (!Deflate::Compress(source.data(), source.size(), out))
	{
		lua_pushnil(L);
		return 1;
	}

	PushBytes(L, out);
	return 1;
}

int LuaCodecInflate(lua_State* L)
{
	const std::vector<uint8_t> source = BytesArg(L, 1);
	std::vector<uint8_t> out;

	if (source.empty() || !Deflate::Inflate(source.data(), source.size(), out))
	{
		lua_pushnil(L);
		return 1;
	}

	PushBytes(L, out);
	return 1;
}

int LuaCodecCrc32(lua_State* L)
{
	const std::vector<uint8_t> source = BytesArg(L, 1);
	lua_pushinteger(L, static_cast<lua_Integer>(Deflate::Crc32(source.data(), source.size())));
	return 1;
}

float ClampUnit(double value)
{
	if (value <= 0.0)
		return 0.0f;

	if (value >= 1.0)
		return 1.0f;

	return static_cast<float>(value);
}

float ReadGameSeVolume()
{
	if (!IsMeasuredGameBuild())
		return 1.0f;

	uint32_t raw = 0;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSeVolume)), raw))
		return 1.0f;

	if (raw > GameOffsets::kSeVolumeFull)
		return 1.0f;

	return static_cast<float>(raw) / static_cast<float>(GameOffsets::kSeVolumeFull);
}

void ScaleSamples(std::vector<short>& samples, float gain)
{
	if (gain >= 0.999f)
		return;

	for (short& sample : samples)
	{
		const float scaled = static_cast<float>(sample) * gain;

		if (scaled >= 32767.0f)
			sample = 32767;
		else if (scaled <= -32768.0f)
			sample = -32768;
		else
			sample = static_cast<short>(std::lround(scaled));
	}
}

int PlayDecodedPcm(lua_State* L, AudioFile::Pcm& pcm, float requestedVolume)
{
	const float gain = ClampUnit(static_cast<double>(ReadGameSeVolume()) * static_cast<double>(requestedVolume));

	if (gain <= 0.0005f)
	{
		lua_pushboolean(L, 1);
		return 1;
	}

	ScaleSamples(pcm.samples, gain);

	if (!SoundOutput::Play(std::move(pcm.samples), pcm.channels, pcm.rate))
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "no sound device accepted the audio");
		return 2;
	}

	lua_pushboolean(L, 1);
	return 1;
}

int LuaSoundPlayFile(lua_State* L)
{
	const char* const path = luaL_checkstring(L, 1);
	const float volume = ClampUnit(luaL_optnumber(L, 2, 1.0));

	AudioFile::Pcm pcm = {};
	char why[192] = {};

	if (!AudioFile::Decode(path, pcm, why, sizeof(why)))
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, why[0] != '\0' ? why : "could not decode audio file");
		return 2;
	}

	return PlayDecodedPcm(L, pcm, volume);
}

int LuaSoundPlayArchive(lua_State* L)
{
	const char* const folder = luaL_checkstring(L, 1);
	const char* const file = luaL_checkstring(L, 2);
	const float volume = ClampUnit(luaL_optnumber(L, 3, 1.0));

	std::vector<uint8_t> bytes;

	if (!DataArchive::Read(folder, file, bytes))
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "sound was not found in the game archive");
		return 2;
	}

	AudioFile::Pcm pcm = {};
	char why[192] = {};

	if (!AudioFile::DecodeBytes(bytes, pcm, why, sizeof(why)))
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, why[0] != '\0' ? why : "could not decode game sound");
		return 2;
	}

	return PlayDecodedPcm(L, pcm, volume);
}

int LuaSoundStop(lua_State*)
{
	SoundOutput::Stop();
	return 0;
}

int LuaSoundIsPlaying(lua_State* L)
{
	lua_pushboolean(L, SoundOutput::IsPlaying() ? 1 : 0);
	return 1;
}

int LuaSoundGameVolume(lua_State* L)
{
	lua_pushnumber(L, static_cast<lua_Number>(ReadGameSeVolume()));
	return 1;
}

int LuaSoundSupportedFormats(lua_State* L)
{
	lua_createtable(L, 3, 0);
	lua_pushstring(L, "wav");
	lua_rawseti(L, -2, 1);
	lua_pushstring(L, "ogg");
	lua_rawseti(L, -2, 2);
	lua_pushstring(L, "mp3");
	lua_rawseti(L, -2, 3);
	return 1;
}

void AddFunctions(lua_State* L, const char* table, const luaL_Reg* funcs)
{
	lua_getglobal(L, "uni2");
	lua_getfield(L, -1, table);

	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, -3, table);
	}

	luaL_setfuncs(L, funcs, 0);
	lua_pop(L, 2);
}

}

void LuaHost::RegisterMediaBindings(lua_State* L)
{
	static const luaL_Reg kMusic[] = {
		{ "is_ready", LuaMusicIsReady },
		{ "tracks", LuaMusicTracks },
		{ "tags", LuaMusicTags },
		{ "user_tracks", LuaMusicUserTracks },
		{ "soundpacks", LuaMusicSoundpacks },
		{ "apply_soundpack", LuaMusicApplySoundpack },
		{ "play", LuaMusicPlay },
		{ "stop", LuaMusicStop },
		{ "now_playing", LuaMusicNowPlaying },
		{ "import", LuaMusicImport },
		{ "rescan", LuaMusicRescan },
		{ "cover", LuaMusicCover },
		{ "set_cover", LuaMusicSetCover },
		{ "clear_cover", LuaMusicClearCover },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kImage[] = {
		{ "load", LuaImageLoad },
		{ "size", LuaImageSize },
		{ "failed", LuaImageFailed },
		{ "reload", LuaImageReload },
		{ "release", LuaImageRelease },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kUi[] = {
		{ "image", LuaUiImage },
		{ "draw_image", LuaUiDrawImage },
		{ "image_button", LuaUiImageButton },
		{ "selectable", LuaUiSelectable },
		{ "progress_bar", LuaUiProgressBar },
		{ "get_clipboard", LuaUiGetClipboard },
		{ "begin_child", LuaUiBeginChild },
		{ "end_child", LuaUiEndChild },
		{ "push_id", LuaUiPushId },
		{ "pop_id", LuaUiPopId },
		{ "begin_group", LuaUiBeginGroup },
		{ "end_group", LuaUiEndGroup },
		{ "input_text_multiline", LuaUiInputTextMultiline },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kFs[] = {
		{ "open_file", LuaFsOpenFile },
		{ "take_file", LuaFsTakeFile },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kDrop[] = {
		{ "accept", LuaDropAccept },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kCodec[] = {
		{ "base64_encode", LuaCodecBase64Encode },
		{ "base64_decode", LuaCodecBase64Decode },
		{ "deflate", LuaCodecDeflate },
		{ "inflate", LuaCodecInflate },
		{ "crc32", LuaCodecCrc32 },
		{ nullptr, nullptr }
	};

	static const luaL_Reg kSound[] = {
		{ "play_file", LuaSoundPlayFile },
		{ "play_archive", LuaSoundPlayArchive },
		{ "stop", LuaSoundStop },
		{ "is_playing", LuaSoundIsPlaying },
		{ "game_volume", LuaSoundGameVolume },
		{ "supported_formats", LuaSoundSupportedFormats },
		{ nullptr, nullptr }
	};

	AddFunctions(L, "music", kMusic);
	AddFunctions(L, "image", kImage);
	AddFunctions(L, "ui", kUi);
	AddFunctions(L, "fs", kFs);
	AddFunctions(L, "drop", kDrop);
	AddFunctions(L, "codec", kCodec);
	AddFunctions(L, "sound", kSound);
}

void LuaHost::MediaBeginFrame(bool anyWindowOpen)
{
	if (anyWindowOpen)
	{
		Images().BeginFrame();
		g_imagesShown = true;
		return;
	}

	if (!g_imagesShown)
		return;

	Images().Release();
	g_imagesShown = false;
}

void LuaHost::MediaRelease()
{
	Images().Release();
	g_imagesShown = false;
}
