#pragma once

#include "D3D9/Overlay12/OverlayTypes.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstdint>

struct ImDrawData;

namespace Overlay12
{
	bool IsEnabled();
	bool BeginFrame(IDirect3DDevice9* device, uint32_t width, uint32_t height);
	bool IsRecording();
	void EndFrame();

	void AppendQuads(const OverlayVertex* vertices, uint32_t vertexCount, IDirect3DTexture9* texture, int blend);
	void AppendRmlDraw(const OverlayVertex* vertices, uint32_t vertexCount, const uint32_t* indices,
		uint32_t indexCount, uint64_t textureId, const float mvp[16], bool hasScissor, const D3D12_RECT& scissor);
	void RecordImGui(ImDrawData* drawData);

	uint64_t CreateNativeTexture(uint32_t width, uint32_t height, DXGI_FORMAT format, const uint8_t* pixels,
		uint32_t rowBytes);
	void UpdateNativeTexture(uint64_t id, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
		const uint8_t* pixels, uint32_t srcRowBytes);
	void ReleaseNativeTexture(uint64_t id);

	void OnTextureBuried(IDirect3DTexture9* texture);
	void InvalidateImGuiTextures();
	void OnDeviceLost();

	bool HasContent();
	void Composite(ID3D12GraphicsCommandList* list, ID3D12Resource* target, int ringSlot);
	void ReleaseRenderResources();
}
