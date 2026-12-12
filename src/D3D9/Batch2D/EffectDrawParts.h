#pragma once

#include "D3D9/Batch2D/EffectBatchRenderer.h"
#include "D3D9/Batch2D/EffectProgram.h"
#include "D3D9/Batch2D/RegisterSnapshot.h"
#include "D3D9/Batch2D/ReplayResources.h"

#include <d3d9.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Batch2D
{
	class ProgramCache
	{
	public:
		const EffectProgram* For(const void* effect, const char* technique, bool pretransformed, char* reason,
			size_t capacity, uint32_t passIndex = 0);
		void Clear();

	private:
		struct Key
		{
			const void* effect = nullptr;
			uint32_t passIndex = 0;
			bool pretransformed = false;
			char technique[64] = {};

			bool operator==(const Key& other) const
			{
				return effect == other.effect && passIndex == other.passIndex &&
					pretransformed == other.pretransformed &&
					std::strcmp(technique, other.technique) == 0;
			}
		};

		struct KeyHash
		{
			size_t operator()(const Key& key) const
			{
				size_t hash = std::hash<const void*>()(key.effect);
				hash ^= static_cast<size_t>(key.passIndex) * 0x9e3779b9u + (hash << 6) + (hash >> 2);
				hash ^= static_cast<size_t>(key.pretransformed ? 1u : 0u) + 0x9e3779b9u + (hash << 6) + (hash >> 2);
				for (const char* p = key.technique; *p != '\0'; ++p)
					hash = hash * 131u + static_cast<unsigned char>(*p);
				return hash;
			}
		};

		struct Entry
		{
			std::unique_ptr<EffectProgram> program;
			std::string failure;
		};

		std::unordered_map<Key, Entry, KeyHash> m_programs;
	};

	bool PackStages(const EffectProgram& program, const void* effect, const RegisterSnapshot& registers,
		std::vector<uint8_t>& vertex, std::vector<uint8_t>& pixel, char* reason, size_t capacity);

	D3D12_VIEWPORT GameViewport(const D3DVIEWPORT9& game);
	ScreenScale BoundScreenScale();

	bool BindSamplers(const EffectProgram& program, const void* effect, IDirect3DBaseTexture9* drawTexture, bool drawLinear,
		ITextureSource& textures, EffectDraw& draw, char* reason, size_t capacity);
}
