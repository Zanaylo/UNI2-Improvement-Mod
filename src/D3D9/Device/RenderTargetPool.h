#pragma once

#include <d3d9.h>

namespace RenderTargetPool
{
	using CreateTexture_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD,
		D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
	using CreateSurface_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT,
		D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*);

	HRESULT AcquireTexture(CreateTexture_t original, IDirect3DDevice9* device, UINT width, UINT height,
		UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9** texture, HANDLE* shared);
	HRESULT AcquireRenderTarget(CreateSurface_t original, IDirect3DDevice9* device, UINT width, UINT height,
		D3DFORMAT format, D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL lockable,
		IDirect3DSurface9** surface, HANDLE* shared);
	HRESULT AcquireDepthStencil(CreateSurface_t original, IDirect3DDevice9* device, UINT width, UINT height,
		D3DFORMAT format, D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL discard,
		IDirect3DSurface9** surface, HANDLE* shared);

	void Attach(IDirect3DDevice9* device);
	void Flush();
	void OnDeviceLost();
	int HeldCount();
	const char* StatusText();
}
