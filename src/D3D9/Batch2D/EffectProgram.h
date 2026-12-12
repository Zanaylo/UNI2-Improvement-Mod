#pragma once

#include "Core/ComRef.h"
#include "D3D9/Batch2D/ConstantPacking.h"
#include "D3D9/Batch2D/EffectSource.h"
#include "D3D9/Batch2D/EffectSources.h"

#include <d3dcommon.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Batch2D
{
	struct StageProgram
	{
		ComRef<ID3DBlob> code;
		std::vector<ConstantSlot> constants;
		uint32_t constantBytes = 0;
	};

	struct SamplerBinding
	{
		std::string name;
		uint32_t textureSlot;
		uint32_t samplerSlot;
		SamplerSpec spec;
	};

	class EffectProgram
	{
	public:
		static constexpr uint32_t kMostSlots = 8;

		bool Build(const EffectSources::Record& record, const char* technique, bool pretransformed, char* status,
			size_t capacity, uint32_t passIndex = 0);

		const StageProgram& Vertex() const { return m_vertex; }
		const StageProgram& Pixel() const { return m_pixel; }
		const std::vector<SamplerBinding>& Samplers() const { return m_samplers; }
		const std::vector<RegisterBinding>& Registers() const { return m_registers; }

	private:
		bool Compile(const std::string& program, const EffectSources::Record& record, const char* entry, const char* target,
			StageProgram& stage, char* status, size_t capacity);
		bool Reflect(StageProgram& stage, bool pixel, const std::string& code, char* status, size_t capacity);

		StageProgram m_vertex;
		StageProgram m_pixel;
		std::vector<SamplerBinding> m_samplers;
		std::vector<RegisterBinding> m_registers;
	};
}
