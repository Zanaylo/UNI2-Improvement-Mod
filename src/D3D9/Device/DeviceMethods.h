#pragma once

namespace DeviceMethods
{
	constexpr int kCount = 119;

	constexpr int kReset = 16;
	constexpr int kPresent = 17;
	constexpr int kSetDialogBoxMode = 20;
	constexpr int kCreateTexture = 23;
	constexpr int kCreateVolumeTexture = 24;
	constexpr int kCreateCubeTexture = 25;
	constexpr int kCreateVertexBuffer = 26;
	constexpr int kCreateIndexBuffer = 27;
	constexpr int kCreateRenderTarget = 28;
	constexpr int kCreateDepthStencilSurface = 29;
	constexpr int kStretchRect = 34;
	constexpr int kCreateOffscreenPlainSurface = 36;
	constexpr int kSetRenderTarget = 37;
	constexpr int kClear = 43;
	constexpr int kSetTransform = 44;
	constexpr int kSetRenderState = 57;
	constexpr int kSetTextureStageState = 67;
	constexpr int kSetSamplerState = 69;
	constexpr int kSetSoftwareVertexProcessing = 77;
	constexpr int kDrawPrimitive = 81;
	constexpr int kDrawIndexedPrimitive = 82;
	constexpr int kDrawPrimitiveUP = 83;
	constexpr int kDrawIndexedPrimitiveUP = 84;
	constexpr int kSetFVF = 89;
	constexpr int kSetVertexShaderConstantF = 94;
	constexpr int kSetStreamSource = 100;
	constexpr int kSetStreamSourceFreq = 102;
	constexpr int kSetPixelShaderConstantF = 109;
	constexpr int kCreateQuery = 118;

	const char* Name(int method);
}
