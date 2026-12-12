#pragma once

#include "D3D9/Device/StageDetail.h"

#include <d3d12.h>
#include <d3d9.h>

#include <cstdint>
#include <string>

namespace FrameReplay
{
	enum class Mode
	{
		Independent,
		Chained,
		CheckEachEvent,
		Timed,
		TimedSpan,
		Matrices,
		Predict,
		PredictCheck,
	};

	bool Start(int ticks, Mode mode);
	bool StartPredicting(int testRate);
	bool StartNative(IDirect3DDevice9* device);
	void SetPredictionEnabled(bool on, int testRate);
	bool IsPredictionEnabled();
	ID3D12Resource* CurrentPicture(uint32_t& serial);
	void OnDeviceLost();
	void Stop();
	bool IsActive();
	const char* StatusText();
	bool ModEffectsBlockPrediction();
	std::string Report();

	void OnFrame();
	void OnDraw(IDirect3DDevice9* device);
	void BeforeDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw, const void* caller);
	void AfterDraw();
	void BeforeUnobservedDraw(const void* caller);
	void AfterUnobservedDraw(IDirect3DDevice9* device, const void* caller);
	bool TryRecordFixedPrimitiveUP(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT primitiveCount,
		const void* vertexData, UINT stride);
	void OnClear(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR colour, float z, DWORD stencil);
	void OnColorFill(IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR colour);
	void OnStretchRect(IDirect3DSurface9* source, const RECT* sourceRect, IDirect3DSurface9* destination, const RECT* destinationRect);
	struct ScreenPass
	{
		static constexpr int kTextures = 4;
		static constexpr int kConstants = 12;

		IDirect3DSurface9* target;
		D3D12_SHADER_BYTECODE shader;
		IDirect3DBaseTexture9* textures[kTextures];
		bool linearFirst;
		float constants[kConstants];
		uint64_t shaderKey = 0;
	};

	class RecordedScreenPass
	{
	public:
		explicit RecordedScreenPass(const ScreenPass& pass);
		~RecordedScreenPass();

		RecordedScreenPass(const RecordedScreenPass&) = delete;
		RecordedScreenPass& operator=(const RecordedScreenPass&) = delete;

	private:
		IDirect3DSurface9* m_target = nullptr;
		IDirect3DSurface9* m_resyncTarget = nullptr;
	};

	class RecordedDetailDraw
	{
	public:
		RecordedDetailDraw(IDirect3DDevice9* device, const StageDetail::IndexedDraw& draw, float scaleX, float scaleY);
		~RecordedDetailDraw();

		RecordedDetailDraw(const RecordedDetailDraw&) = delete;
		RecordedDetailDraw& operator=(const RecordedDetailDraw&) = delete;

	private:
		IDirect3DSurface9* m_target = nullptr;
	};
}
