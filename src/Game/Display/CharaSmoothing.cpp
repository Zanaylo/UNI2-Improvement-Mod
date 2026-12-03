#include "Game/Display/CharaSmoothing.h"

#include "Core/Config/interfaces.h"
#include "Core/logger.h"
#include "D3D9/Device/ScaledTargets.h"
#include "Game/Display/CharaShaderText.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr DWORD kSpriteStage = 0;
constexpr UINT kOneRegister = 1;
constexpr size_t kCacheSlots = 128;

struct SizeEntry
{
	const IDirect3DBaseTexture9* texture;
	float texel[4];
	bool known;
};

volatile long g_live = 0;
char g_status[128] = "off";
SizeEntry g_sizeCache[kCacheSlots] = {};
float g_lastTexel[4] = {};
bool g_hasUploaded = false;

size_t SlotFor(const IDirect3DBaseTexture9* texture)
{
	const uintptr_t bits = reinterpret_cast<uintptr_t>(texture);
	return ((bits >> 4) ^ (bits >> 11)) & (kCacheSlots - 1);
}

void ClearCache()
{
	std::memset(g_sizeCache, 0, sizeof(g_sizeCache));
	g_hasUploaded = false;
}

void Upload(IDirect3DDevice9* device, const float (&texel)[4])
{
	if (g_hasUploaded && std::memcmp(g_lastTexel, texel, sizeof(texel)) == 0)
		return;

	device->SetPixelShaderConstantF(CharaShaderText::kTexelRegister, texel, kOneRegister);
	std::memcpy(g_lastTexel, texel, sizeof(texel));
	g_hasUploaded = true;
}

bool SpriteTexel(IDirect3DDevice9* device, float (&texel)[4])
{
	IDirect3DBaseTexture9* texture = nullptr;

	if (FAILED(device->GetTexture(kSpriteStage, &texture)) || texture == nullptr)
		return false;

	SizeEntry& entry = g_sizeCache[SlotFor(texture)];

	if (entry.texture == texture)
	{
		texture->Release();

		if (!entry.known)
			return false;

		std::memcpy(texel, entry.texel, sizeof(texel));
		return true;
	}

	D3DSURFACE_DESC desc = {};
	const bool known = texture->GetType() == D3DRTYPE_TEXTURE &&
		SUCCEEDED(static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc)) && desc.Width > 0 &&
		desc.Height > 0;

	texture->Release();

	entry.texture = texture;
	entry.known = known;

	if (!known)
		return false;

	entry.texel[0] = 1.0f / static_cast<float>(desc.Width);
	entry.texel[1] = 1.0f / static_cast<float>(desc.Height);
	entry.texel[2] = static_cast<float>(desc.Width);
	entry.texel[3] = static_cast<float>(desc.Height);
	std::memcpy(texel, entry.texel, sizeof(texel));
	return true;
}

}

bool CharaSmoothing::Rewrite(const char* source, UINT bytes, std::string& out)
{
	if (!ScaledTargets::ScalesSceneLayer() || ScaledTargets::IsReduced())
		return false;

	int replaced = 0;

	if (!CharaShaderText::Rewrite(std::string(source, bytes), out, replaced))
		return false;

	LOG("CharaSmoothing: %d character colour lookup(s) sample smoothly when magnified", replaced);
	return true;
}

void CharaSmoothing::NoteCompiled(bool compiled)
{
	InterlockedExchange(&g_live, compiled ? 1 : 0);
	sprintf_s(g_status, compiled ? "on, characters are smoothed where they are drawn larger"
		: "the smoothed character shader did not compile, the game's shader is used");
	LOG("CharaSmoothing: %s", g_status);
}

void CharaSmoothing::BeforeDraw(IDirect3DDevice9* device)
{
	if (InterlockedCompareExchange(&g_live, 0, 0) == 0)
		return;

	float texel[4] = {};

	if (g_modVals.smoothCharacters && ScaledTargets::BoundIsScaled() && !ScaledTargets::IsReduced())
		SpriteTexel(device, texel);

	Upload(device, texel);
}

void CharaSmoothing::OnPresent()
{
	ClearCache();
}

void CharaSmoothing::OnDeviceLost()
{
	ClearCache();
}

bool CharaSmoothing::IsActive()
{
	return InterlockedCompareExchange(&g_live, 0, 0) != 0;
}

const char* CharaSmoothing::StatusText()
{
	return g_status;
}
