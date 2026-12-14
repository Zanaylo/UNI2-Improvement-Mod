#include "D3D9/Batch2D/EffectDrawParts.h"

#include "D3D9/Batch2D/ConstantPacking.h"
#include "D3D9/Batch2D/EffectCalls.h"
#include "D3D9/Batch2D/EffectSampler.h"
#include "D3D9/Batch2D/EffectSources.h"
#include "D3D9/Device/ScaledTargets.h"

#include <cstdio>

namespace Batch2D {

namespace {

constexpr size_t kStatusSize = 256;

// BgGrade writes its added constants with Set*ShaderConstantF, so the effect's own copy of them is stale.
class PassRegisters : public IParameterSource
{
public:
	PassRegisters(const void* effect, const RegisterSnapshot& snapshot, bool pixel, const std::vector<RegisterBinding>& registers)
		: m_effect(effect), m_snapshot(snapshot), m_pixel(pixel), m_registers(registers)
	{
	}

	bool Floats(const char* name, float* values, uint32_t count) override
	{
		const RegisterBinding* binding = Find(name);
		return binding != nullptr ? m_snapshot.Read(m_pixel, binding->index, values, count) : m_effect.Floats(name, values, count);
	}

	bool Matrix(const char* name, float* values) override
	{
		const RegisterBinding* binding = Find(name);
		return binding != nullptr ? m_snapshot.Read(m_pixel, binding->index, values, kMatrixFloats) : m_effect.Matrix(name, values);
	}

private:
	const RegisterBinding* Find(const char* name) const
	{
		if (!m_snapshot.Taken())
			return nullptr;

		for (const RegisterBinding& binding : m_registers)
		{
			if (binding.name == name)
				return &binding;
		}

		return nullptr;
	}

	EffectCalls::EffectParameters m_effect;
	const RegisterSnapshot& m_snapshot;
	bool m_pixel;
	const std::vector<RegisterBinding>& m_registers;
};

bool PackStage(const StageProgram& stage, IParameterSource& source, std::vector<uint8_t>& constants, char* reason, size_t capacity)
{
	constants.assign(stage.constantBytes, 0);
	std::string culprit;
	const char* refusal = PackConstants(stage.constants, source, constants.data(), static_cast<uint32_t>(constants.size()), culprit);
	if (refusal != nullptr)
		sprintf_s(reason, capacity, "constant %s: %s", culprit.c_str(), refusal);

	return refusal == nullptr;
}

bool BindSampler(const SamplerBinding& sampler, const void* effect, IDirect3DBaseTexture9* drawTexture, bool drawLinear,
	ITextureSource& textures, EffectDraw& draw, char* reason, size_t capacity)
{
	IDirect3DBaseTexture9* texture = drawTexture;
	if (!sampler.spec.texture.empty())
	{
		const void* parameter = EffectCalls::Parameter(effect, sampler.spec.texture.c_str());
		texture = parameter != nullptr ? EffectCalls::Texture(effect, parameter) : nullptr;
		textures.Hold(texture);
	}

	if (sampler.samplerSlot < EffectProgram::kMostSlots)
		draw.samplers[sampler.samplerSlot] = ToSampler(sampler.spec, drawLinear);

	draw.textureCount = TextureTableWidth(draw.textureCount, sampler.textureSlot, EffectProgram::kMostSlots);

	return sampler.textureSlot >= EffectProgram::kMostSlots ||
		textures.Resolve(texture, draw.textures[sampler.textureSlot], reason, capacity);
}

}

const EffectProgram* ProgramCache::For(const void* effect, const char* technique, bool pretransformed, char* reason,
	size_t capacity, uint32_t passIndex)
{
	Key key = {};
	key.effect = effect;
	key.passIndex = passIndex;
	key.pretransformed = pretransformed;
	if (technique != nullptr)
		strncpy_s(key.technique, technique, _TRUNCATE);

	auto found = m_programs.find(key);
	if (found == m_programs.end())
	{
		Entry entry;
		EffectSources::Record record;
		char status[kStatusSize] = {};
		auto program = std::make_unique<EffectProgram>();
		if (!EffectSources::Of(effect, record))
			entry.failure = "the effect's source was not recorded when it was created";
		else if (program->Build(record, technique, pretransformed, status, sizeof(status), passIndex))
			entry.program = std::move(program);
		else
			entry.failure = status;

		found = m_programs.emplace(key, std::move(entry)).first;
	}

	if (!found->second.program)
		sprintf_s(reason, capacity, "%s", found->second.failure.c_str());

	return found->second.program.get();
}

void ProgramCache::Clear()
{
	m_programs.clear();
}

bool PackStages(const EffectProgram& program, const void* effect, const RegisterSnapshot& registers,
	std::vector<uint8_t>& vertex, std::vector<uint8_t>& pixel, char* reason, size_t capacity)
{
	PassRegisters vertexSource(effect, registers, false, program.Registers());
	PassRegisters pixelSource(effect, registers, true, program.Registers());
	return PackStage(program.Vertex(), vertexSource, vertex, reason, capacity) &&
		PackStage(program.Pixel(), pixelSource, pixel, reason, capacity);
}

D3D12_VIEWPORT GameViewport(const D3DVIEWPORT9& game)
{
	return { static_cast<float>(game.X), static_cast<float>(game.Y), static_cast<float>(game.Width), static_cast<float>(game.Height),
		game.MinZ, game.MaxZ };
}

ScreenScale BoundScreenScale()
{
	if (!ScaledTargets::BoundIsScaled())
		return {};

	return { ScaledTargets::ScaleX(), ScaledTargets::ScaleY() };
}

bool BindSamplers(const EffectProgram& program, const void* effect, IDirect3DBaseTexture9* drawTexture, bool drawLinear,
	ITextureSource& textures, EffectDraw& draw, char* reason, size_t capacity)
{
	for (D3D12_SAMPLER_DESC& sampler : draw.samplers)
		sampler = ToSampler(SamplerSpec(), drawLinear);

	draw.textureCount = 0;

	for (const SamplerBinding& sampler : program.Samplers())
	{
		if (!BindSampler(sampler, effect, drawTexture, drawLinear, textures, draw, reason, capacity))
			return false;
	}

	return true;
}

}
