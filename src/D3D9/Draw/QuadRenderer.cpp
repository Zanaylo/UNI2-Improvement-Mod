#include "D3D9/Draw/QuadRenderer.h"

#include "D3D9/Draw/ColourAlpha.h"
#include "D3D9/Overlay12/OverlayCompositor.h"

#include <cmath>
#include <vector>

namespace {

struct Vertex
{
	float x;
	float y;
	float z;
	float rhw;
	uint32_t color;
	float u;
	float v;
};

constexpr DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

constexpr int kVerticesPerQuad = 6;
constexpr size_t kInitialCapacity = 2048 * kVerticesPerQuad;

IDirect3DDevice9* g_device = nullptr;
IDirect3DStateBlock9* g_stateBlock = nullptr;
IDirect3DTexture9* g_white = nullptr;
bool g_gpuActive = false;
bool g_openedScene = false;
int g_blend = QuadRenderer::Blend_Normal;
int g_opacity = ColourAlpha::kOpaque;

std::vector<Vertex> g_batch;
std::vector<Overlay12::OverlayVertex> g_overlayBatch;
IDirect3DTexture9* g_batchTexture = nullptr;

bool EnsureWhiteTexture(IDirect3DDevice9* device)
{
	if (g_white != nullptr)
		return true;

	if (FAILED(device->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &g_white, nullptr)))
		return false;

	D3DLOCKED_RECT locked = {};
	if (FAILED(g_white->LockRect(0, &locked, nullptr, 0)))
	{
		g_white->Release();
		g_white = nullptr;
		return false;
	}

	*static_cast<uint32_t*>(locked.pBits) = 0xFFFFFFFF;
	g_white->UnlockRect(0);
	return true;
}

void ApplyBlendState(IDirect3DDevice9* device, int blend)
{
	if (blend == QuadRenderer::Blend_Additive)
	{
		device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
		device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
		return;
	}

	if (blend == QuadRenderer::Blend_Subtractive)
	{
		device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
		device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
		return;
	}

	device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
}

bool EnsureGpuActive()
{
	if (g_gpuActive)
		return true;

	if (g_device == nullptr || !EnsureWhiteTexture(g_device))
		return false;

	if (g_stateBlock == nullptr)
	{
		if (FAILED(g_device->CreateStateBlock(D3DSBT_ALL, &g_stateBlock)))
			return false;
	}
	else if (FAILED(g_stateBlock->Capture()))
	{
		return false;
	}

	g_openedScene = SUCCEEDED(g_device->BeginScene());
	if (!g_openedScene)
		return false;

	g_device->SetVertexShader(nullptr);
	g_device->SetPixelShader(nullptr);
	g_device->SetFVF(kFvf);

	g_device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	g_device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	g_device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	g_device->SetRenderState(D3DRS_ZENABLE, FALSE);
	g_device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	g_device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	g_device->SetRenderState(D3DRS_LIGHTING, FALSE);
	g_device->SetRenderState(D3DRS_FOGENABLE, FALSE);
	g_device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
	g_device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
	g_device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x0f);
	g_device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
	ApplyBlendState(g_device, g_blend);

	g_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	g_device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	g_device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	g_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	g_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	g_device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	g_device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	g_device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

	g_device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
	g_device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
	g_device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	g_device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
	g_device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

	g_gpuActive = true;
	return true;
}

void Flush()
{
	if (g_device == nullptr || g_batch.empty())
		return;

	if (Overlay12::IsRecording())
	{
		g_overlayBatch.clear();
		g_overlayBatch.reserve(g_batch.size());

		for (const Vertex& v : g_batch)
			g_overlayBatch.push_back({ v.x, v.y, v.u, v.v, v.color });

		Overlay12::AppendQuads(g_overlayBatch.data(), static_cast<uint32_t>(g_overlayBatch.size()),
			g_batchTexture, g_blend);
		g_batch.clear();
		return;
	}

	if (!EnsureGpuActive())
	{
		g_batch.clear();
		return;
	}

	g_device->SetTexture(0, g_batchTexture != nullptr ? g_batchTexture : g_white);
	g_device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(g_batch.size() / 3),
		g_batch.data(), sizeof(Vertex));

	g_batch.clear();
}

struct Corners
{
	uint32_t topLeft;
	uint32_t topRight;
	uint32_t bottomLeft;
	uint32_t bottomRight;
};

void PushQuadCorners(IDirect3DTexture9* texture, float x, float y, float width, float height,
	float u0, float v0, float u1, float v1, const Corners& colours)
{
	if (g_device == nullptr || width <= 0.0f || height <= 0.0f)
		return;

	if (texture != g_batchTexture)
	{
		Flush();
		g_batchTexture = texture;
	}

	const float left = x - 0.5f;
	const float top = y - 0.5f;
	const float right = left + width;
	const float bottom = top + height;

	const Vertex topLeft     = { left,  top,    0.0f, 1.0f, ColourAlpha::Faded(colours.topLeft, g_opacity),     u0, v0 };
	const Vertex topRight    = { right, top,    0.0f, 1.0f, ColourAlpha::Faded(colours.topRight, g_opacity),    u1, v0 };
	const Vertex bottomLeft  = { left,  bottom, 0.0f, 1.0f, ColourAlpha::Faded(colours.bottomLeft, g_opacity),  u0, v1 };
	const Vertex bottomRight = { right, bottom, 0.0f, 1.0f, ColourAlpha::Faded(colours.bottomRight, g_opacity), u1, v1 };

	g_batch.push_back(topLeft);
	g_batch.push_back(topRight);
	g_batch.push_back(bottomLeft);
	g_batch.push_back(topRight);
	g_batch.push_back(bottomRight);
	g_batch.push_back(bottomLeft);
}

void PushQuadShaded(IDirect3DTexture9* texture, float x, float y, float width, float height,
	float u0, float v0, float u1, float v1, uint32_t topColor, uint32_t bottomColor)
{
	PushQuadCorners(texture, x, y, width, height, u0, v0, u1, v1,
		{ topColor, topColor, bottomColor, bottomColor });
}

void PushQuad(IDirect3DTexture9* texture, float x, float y, float width, float height,
	float u0, float v0, float u1, float v1, uint32_t color)
{
	PushQuadShaded(texture, x, y, width, height, u0, v0, u1, v1, color, color);
}

void PushQuadRotated(IDirect3DTexture9* texture, float x, float y, float width, float height,
	float pivotX, float pivotY, float radians, float u0, float v0, float u1, float v1,
	uint32_t color)
{
	if (g_device == nullptr || width <= 0.0f || height <= 0.0f)
		return;

	if (texture != g_batchTexture)
	{
		Flush();
		g_batchTexture = texture;
	}

	const float sine = sinf(radians);
	const float cosine = cosf(radians);
	const float centreX = x + pivotX - 0.5f;
	const float centreY = y + pivotY - 0.5f;

	const float cornerX[4] = { -pivotX, width - pivotX, -pivotX, width - pivotX };
	const float cornerY[4] = { -pivotY, -pivotY, height - pivotY, height - pivotY };
	const float cornerU[4] = { u0, u1, u0, u1 };
	const float cornerV[4] = { v0, v0, v1, v1 };

	const uint32_t faded = ColourAlpha::Faded(color, g_opacity);
	Vertex corners[4] = {};

	for (int i = 0; i < 4; ++i)
	{
		corners[i].x = centreX + cornerX[i] * cosine - cornerY[i] * sine;
		corners[i].y = centreY + cornerX[i] * sine + cornerY[i] * cosine;
		corners[i].z = 0.0f;
		corners[i].rhw = 1.0f;
		corners[i].color = faded;
		corners[i].u = cornerU[i];
		corners[i].v = cornerV[i];
	}

	g_batch.push_back(corners[0]);
	g_batch.push_back(corners[1]);
	g_batch.push_back(corners[2]);
	g_batch.push_back(corners[1]);
	g_batch.push_back(corners[3]);
	g_batch.push_back(corners[2]);
}

}

bool QuadRenderer::Begin(IDirect3DDevice9* device)
{
	if (device == nullptr || g_device != nullptr)
		return false;

	g_device = device;
	g_gpuActive = false;

	if (g_batch.capacity() < kInitialCapacity)
		g_batch.reserve(kInitialCapacity);

	g_batch.clear();
	g_batchTexture = nullptr;
	g_blend = Blend_Normal;
	g_opacity = ColourAlpha::kOpaque;

	return true;
}

void QuadRenderer::SetOpacity(int percent)
{
	g_opacity = percent;
}

int QuadRenderer::GetOpacity()
{
	return g_opacity;
}

void QuadRenderer::SetBlend(int blend)
{
	if (g_device == nullptr || blend == g_blend)
		return;

	Flush();
	g_blend = blend;

	if (g_gpuActive)
		ApplyBlendState(g_device, blend);
}

void QuadRenderer::End()
{
	if (g_device == nullptr)
		return;

	Flush();
	g_blend = Blend_Normal;

	if (g_gpuActive)
	{
		g_device->SetTexture(0, nullptr);

		if (g_openedScene)
		{
			g_device->EndScene();
			g_openedScene = false;
		}

		if (g_stateBlock != nullptr)
			g_stateBlock->Apply();

		g_gpuActive = false;
	}

	g_device = nullptr;
}

void QuadRenderer::OnDeviceLost()
{
	if (g_stateBlock != nullptr)
	{
		g_stateBlock->Release();
		g_stateBlock = nullptr;
	}

	if (g_white != nullptr)
	{
		g_white->Release();
		g_white = nullptr;
	}

	g_batch.clear();
	g_batchTexture = nullptr;
}

bool QuadRenderer::HoldsDeviceResources()
{
	return g_stateBlock != nullptr;
}

void QuadRenderer::FillRect(float x, float y, float width, float height, uint32_t color)
{
	PushQuad(nullptr, x, y, width, height, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

void QuadRenderer::FillRectVertical(float x, float y, float width, float height, uint32_t top,
	uint32_t bottom)
{
	PushQuadShaded(nullptr, x, y, width, height, 0.0f, 0.0f, 1.0f, 1.0f, top, bottom);
}

void QuadRenderer::FillRectHorizontal(float x, float y, float width, float height, uint32_t left,
	uint32_t right)
{
	FillRectCorners(x, y, width, height, left, right, left, right);
}

void QuadRenderer::FillRectCorners(float x, float y, float width, float height, uint32_t topLeft,
	uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight)
{
	PushQuadCorners(nullptr, x, y, width, height, 0.0f, 0.0f, 1.0f, 1.0f,
		{ topLeft, topRight, bottomLeft, bottomRight });
}

void QuadRenderer::StrokeRect(float x, float y, float width, float height, float thickness,
	uint32_t color)
{
	if (thickness <= 0.0f || width <= 0.0f || height <= 0.0f)
		return;

	FillRect(x, y, width, thickness, color);
	FillRect(x, y + height - thickness, width, thickness, color);
	FillRect(x, y + thickness, thickness, height - thickness * 2.0f, color);
	FillRect(x + width - thickness, y + thickness, thickness, height - thickness * 2.0f, color);
}

void QuadRenderer::FillCircle(float cx, float cy, float radius, uint32_t color, int segments)
{
	if (g_device == nullptr || radius <= 0.0f)
		return;

	if (segments < 8)
		segments = 8;
	if (segments > 64)
		segments = 64;

	if (g_batchTexture != nullptr)
	{
		Flush();
		g_batchTexture = nullptr;
	}

	const uint32_t faded = ColourAlpha::Faded(color, g_opacity);
	const float centerX = cx - 0.5f;
	const float centerY = cy - 0.5f;
	const float step = 6.28318530718f / static_cast<float>(segments);

	const Vertex center = { centerX, centerY, 0.0f, 1.0f, faded, 0.5f, 0.5f };

	for (int i = 0; i < segments; ++i)
	{
		const float a0 = step * static_cast<float>(i);
		const float a1 = step * static_cast<float>(i + 1);

		const Vertex v0 = { centerX + cosf(a0) * radius, centerY + sinf(a0) * radius, 0.0f, 1.0f, faded, 0.5f, 0.5f };
		const Vertex v1 = { centerX + cosf(a1) * radius, centerY + sinf(a1) * radius, 0.0f, 1.0f, faded, 0.5f, 0.5f };

		g_batch.push_back(center);
		g_batch.push_back(v0);
		g_batch.push_back(v1);
	}
}

void QuadRenderer::TexturedRect(IDirect3DTexture9* texture, float x, float y, float width,
	float height, float u0, float v0, float u1, float v1, uint32_t tint)
{
	PushQuad(texture, x, y, width, height, u0, v0, u1, v1, tint);
}

void QuadRenderer::TexturedRectRotated(IDirect3DTexture9* texture, float x, float y, float width,
	float height, float pivotX, float pivotY, float radians,
	float u0, float v0, float u1, float v1, uint32_t tint)
{
	if (radians == 0.0f)
	{
		PushQuad(texture, x, y, width, height, u0, v0, u1, v1, tint);
		return;
	}

	PushQuadRotated(texture, x, y, width, height, pivotX, pivotY, radians, u0, v0, u1, v1, tint);
}

void QuadRenderer::NineSlice(IDirect3DTexture9* texture, unsigned textureWidth,
	unsigned textureHeight, float x, float y, float width, float height,
	int srcX, int srcY, int srcWidth, int srcHeight,
	int left, int top, int right, int bottom, uint32_t tint)
{
	if (texture == nullptr || textureWidth == 0 || textureHeight == 0)
		return;

	const float su[4] =
	{
		static_cast<float>(srcX),
		static_cast<float>(srcX + left),
		static_cast<float>(srcX + srcWidth - right),
		static_cast<float>(srcX + srcWidth)
	};
	const float sv[4] =
	{
		static_cast<float>(srcY),
		static_cast<float>(srcY + top),
		static_cast<float>(srcY + srcHeight - bottom),
		static_cast<float>(srcY + srcHeight)
	};

	const float du[4] = { x, x + left, x + width - right, x + width };
	const float dv[4] = { y, y + top, y + height - bottom, y + height };

	const float tw = static_cast<float>(textureWidth);
	const float th = static_cast<float>(textureHeight);

	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
		{
			const float dw = du[col + 1] - du[col];
			const float dh = dv[row + 1] - dv[row];
			if (dw <= 0.0f || dh <= 0.0f)
				continue;

			PushQuad(texture, du[col], dv[row], dw, dh,
				su[col] / tw, sv[row] / th, su[col + 1] / tw, sv[row + 1] / th, tint);
		}
	}
}
