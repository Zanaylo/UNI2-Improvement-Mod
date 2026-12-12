#include "Overlay/Rml/RmlRenderD3D9.h"

#include "Core/Formats/ImageDecode.h"
#include "Core/logger.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Overlay12/OverlayCompositor.h"
#include "Overlay/Rml/RmlConvert.h"

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Core.h>

#include <cstring>

namespace {

constexpr DWORD kFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
constexpr int kBytesPerPixel = 4;

D3DMATRIX ToD3D(const float values[16])
{
	D3DMATRIX matrix;
	std::memcpy(&matrix, values, sizeof(matrix));
	return matrix;
}

void SelectTextureStage(IDirect3DDevice9* device, bool textured)
{
	const DWORD op = textured ? D3DTOP_MODULATE : D3DTOP_SELECTARG2;
	device->SetTextureStageState(0, D3DTSS_COLOROP, op);
	device->SetTextureStageState(0, D3DTSS_ALPHAOP, op);
}

}

bool RmlRenderD3D9::BeginFrame(IDirect3DDevice9* device, int width, int height)
{
	if (device == nullptr || width <= 0 || height <= 0)
		return false;

	m_device = device;
	m_hasTransform = false;
	m_scissorEnabled = false;

	if (Overlay12::IsRecording())
	{
		m_recording12 = true;
		Overlay12::MakeOrtho(0.0f, static_cast<float>(width), 0.0f, static_cast<float>(height), m_ortho12);
		return true;
	}

	m_recording12 = false;

	if (FAILED(m_device->CreateStateBlock(D3DSBT_ALL, &m_saved)))
		return false;

	m_device->GetTransform(D3DTS_WORLD, &m_savedWorld);
	m_device->GetTransform(D3DTS_VIEW, &m_savedView);
	m_device->GetTransform(D3DTS_PROJECTION, &m_savedProjection);

	SetupState(width, height);
	return true;
}

void RmlRenderD3D9::EndFrame()
{
	if (m_recording12)
	{
		m_recording12 = false;
		m_hasTransform = false;
		m_scissorEnabled = false;
		return;
	}

	if (m_saved == nullptr)
		return;

	m_device->SetTransform(D3DTS_WORLD, &m_savedWorld);
	m_device->SetTransform(D3DTS_VIEW, &m_savedView);
	m_device->SetTransform(D3DTS_PROJECTION, &m_savedProjection);

	m_saved->Apply();
	m_saved->Release();
	m_saved = nullptr;
	m_hasTransform = false;
}

void RmlRenderD3D9::SetupState(int width, int height)
{
	IDirect3DDevice9* const d = m_device;

	D3DVIEWPORT9 viewport = { 0, 0, static_cast<DWORD>(width), static_cast<DWORD>(height), 0.0f, 1.0f };
	d->SetViewport(&viewport);

	d->SetPixelShader(nullptr);
	d->SetVertexShader(nullptr);
	d->SetFVF(kFvf);

	d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
	d->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
	d->SetRenderState(D3DRS_ZENABLE, FALSE);
	d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
	d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, TRUE);
	d->SetRenderState(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);
	d->SetRenderState(D3DRS_DESTBLENDALPHA, D3DBLEND_INVSRCALPHA);
	d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
	d->SetRenderState(D3DRS_FOGENABLE, FALSE);
	d->SetRenderState(D3DRS_RANGEFOGENABLE, FALSE);
	d->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
	d->SetRenderState(D3DRS_STENCILENABLE, FALSE);
	d->SetRenderState(D3DRS_CLIPPING, TRUE);
	d->SetRenderState(D3DRS_LIGHTING, FALSE);
	d->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
	d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);

	d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
	d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
	d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

	d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
	d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
	d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
	d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
	d->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

	float identity[16] = {};
	RmlConvert::World(0.0f, 0.0f, nullptr, identity);
	const D3DMATRIX view = ToD3D(identity);
	d->SetTransform(D3DTS_VIEW, &view);

	float ortho[16] = {};
	RmlConvert::Ortho(static_cast<float>(width), static_cast<float>(height), ortho);
	const D3DMATRIX projection = ToD3D(ortho);
	d->SetTransform(D3DTS_PROJECTION, &projection);
}

Rml::CompiledGeometryHandle RmlRenderD3D9::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
	Rml::Span<const int> indices)
{
	auto* const geometry = new Geometry();
	geometry->vertices.reserve(vertices.size());
	geometry->indices.reserve(indices.size());

	for (const Rml::Vertex& vertex : vertices)
	{
		geometry->vertices.push_back({ vertex.position.x, vertex.position.y, 0.0f,
			RmlConvert::Argb(vertex.colour.red, vertex.colour.green, vertex.colour.blue, vertex.colour.alpha),
			vertex.tex_coord.x, vertex.tex_coord.y });
	}

	for (const int index : indices)
		geometry->indices.push_back(static_cast<uint32_t>(index));

	return reinterpret_cast<Rml::CompiledGeometryHandle>(geometry);
}

void RmlRenderD3D9::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
	Rml::TextureHandle texture)
{
	const auto* const geometry = reinterpret_cast<const Geometry*>(handle);

	if (geometry == nullptr || geometry->indices.empty())
		return;

	if (m_recording12)
	{
		float world[16] = {};
		float mvp[16] = {};
		RmlConvert::World(translation.x, translation.y, m_hasTransform ? m_transform : nullptr, world);
		Overlay12::MultiplyMatrix(world, m_ortho12, mvp);

		m_scratch12.clear();
		m_scratch12.reserve(geometry->vertices.size());
		for (const Vertex& v : geometry->vertices)
			m_scratch12.push_back({ v.x, v.y, v.u, v.v, v.colour });

		Overlay12::AppendRmlDraw(m_scratch12.data(), static_cast<uint32_t>(m_scratch12.size()),
			geometry->indices.data(), static_cast<uint32_t>(geometry->indices.size()),
			static_cast<uint64_t>(texture), mvp, m_scissorEnabled, m_scissorRect);
		return;
	}

	if (m_saved == nullptr)
		return;

	float world[16] = {};
	RmlConvert::World(translation.x, translation.y, m_hasTransform ? m_transform : nullptr, world);
	const D3DMATRIX matrix = ToD3D(world);
	m_device->SetTransform(D3DTS_WORLD, &matrix);

	if (Overlay12::IsNativeTexture(static_cast<uint64_t>(texture)))
		return;

	m_device->SetTexture(0, reinterpret_cast<IDirect3DTexture9*>(texture));
	SelectTextureStage(m_device, texture != 0);

	m_device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, static_cast<UINT>(geometry->vertices.size()),
		static_cast<UINT>(geometry->indices.size() / 3), geometry->indices.data(), D3DFMT_INDEX32,
		geometry->vertices.data(), sizeof(Vertex));
}

void RmlRenderD3D9::ReleaseGeometry(Rml::CompiledGeometryHandle handle)
{
	delete reinterpret_cast<Geometry*>(handle);
}

Rml::TextureHandle RmlRenderD3D9::Upload(const uint8_t* bgraPremultiplied, int width, int height)
{
	if (width <= 0 || height <= 0 || bgraPremultiplied == nullptr)
		return 0;

	if (Overlay12::IsEnabled())
	{
		const uint64_t id = Overlay12::CreateNativeTexture(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
			DXGI_FORMAT_B8G8R8A8_UNORM, bgraPremultiplied, static_cast<uint32_t>(width) * kBytesPerPixel);
		return static_cast<Rml::TextureHandle>(id);
	}

	IDirect3DDevice9* const device = m_device != nullptr ? m_device : DeviceHooks::GetDevice();

	if (device == nullptr)
		return 0;

	IDirect3DTexture9* texture = nullptr;

	if (FAILED(device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height), 1, D3DUSAGE_DYNAMIC,
		D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr)))
	{
		return 0;
	}

	D3DLOCKED_RECT locked = {};

	if (FAILED(texture->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD)))
	{
		texture->Release();
		return 0;
	}

	const size_t rowBytes = static_cast<size_t>(width) * kBytesPerPixel;

	for (int row = 0; row < height; ++row)
	{
		std::memcpy(static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(row) * locked.Pitch,
			bgraPremultiplied + static_cast<size_t>(row) * rowBytes, rowBytes);
	}

	texture->UnlockRect(0);
	return reinterpret_cast<Rml::TextureHandle>(texture);
}

Rml::TextureHandle RmlRenderD3D9::LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source)
{
	Rml::String file;

	if (!Rml::GetFileInterface()->LoadFile(source, file))
	{
		LOG_WARN("[RmlUi] texture file could not be read: %s", source.c_str());
		return 0;
	}

	const std::vector<uint8_t> blob(file.begin(), file.end());
	ImageDecode::Image image;

	if (!ImageDecode::Decode(blob, image))
	{
		LOG_WARN("[RmlUi] texture file could not be decoded: %s", source.c_str());
		return 0;
	}

	RmlConvert::Premultiply(image.pixels);
	textureDimensions = { image.width, image.height };
	const Rml::TextureHandle handle = Upload(image.pixels.data(), image.width, image.height);

	if (handle == 0)
		LOG_WARN("[RmlUi] texture upload failed: %s (%dx%d)", source.c_str(), image.width, image.height);

	return handle;
}

Rml::TextureHandle RmlRenderD3D9::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
	const size_t pixels = static_cast<size_t>(sourceDimensions.x) * static_cast<size_t>(sourceDimensions.y);

	if (source.size() < pixels * kBytesPerPixel)
		return 0;

	std::vector<uint8_t> bgra(pixels * kBytesPerPixel);
	RmlConvert::RgbaToBgra(source.data(), pixels, bgra.data());
	return Upload(bgra.data(), sourceDimensions.x, sourceDimensions.y);
}

void RmlRenderD3D9::ReleaseTexture(Rml::TextureHandle texture)
{
	if (texture == 0)
		return;

	if (Overlay12::IsNativeTexture(static_cast<uint64_t>(texture)))
	{
		Overlay12::ReleaseNativeTexture(static_cast<uint64_t>(texture));
		return;
	}

	reinterpret_cast<IDirect3DTexture9*>(texture)->Release();
}

void RmlRenderD3D9::EnableScissorRegion(bool enable)
{
	if (m_recording12)
	{
		m_scissorEnabled = enable;
		return;
	}

	if (m_saved != nullptr)
		m_device->SetRenderState(D3DRS_SCISSORTESTENABLE, enable ? TRUE : FALSE);
}

void RmlRenderD3D9::SetScissorRegion(Rml::Rectanglei region)
{
	if (m_recording12)
	{
		m_scissorRect = { region.Left(), region.Top(), region.Right(), region.Bottom() };
		return;
	}

	if (m_saved == nullptr)
		return;

	const RECT rect = { region.Left(), region.Top(), region.Right(), region.Bottom() };
	m_device->SetScissorRect(&rect);
}

void RmlRenderD3D9::SetTransform(const Rml::Matrix4f* transform)
{
	m_hasTransform = transform != nullptr;

	if (m_hasTransform)
		std::memcpy(m_transform, transform->data(), sizeof(m_transform));
}
