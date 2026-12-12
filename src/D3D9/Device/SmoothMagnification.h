#pragma once

#include <d3d9.h>

class SmoothMagnification
{
public:
	explicit SmoothMagnification(IDirect3DDevice9* device);
	~SmoothMagnification();

	static bool Smooths(IDirect3DBaseTexture9* texture, DWORD magFilter);

	SmoothMagnification(const SmoothMagnification&) = delete;
	SmoothMagnification& operator=(const SmoothMagnification&) = delete;

private:
	IDirect3DDevice9* m_device;
	bool m_changed = false;
};
