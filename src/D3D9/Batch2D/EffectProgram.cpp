#include "D3D9/Batch2D/EffectProgram.h"

#include "D3D9/Batch2D/EffectLink.h"
#include "D3D9/Post/HlslCompiler.h"

#include <d3d11shader.h>

#include <cstdio>
#include <cstring>

namespace Batch2D {

namespace {

constexpr const char* kGlobals = "$Globals";
constexpr const char* kLinkBuffer = "LinkDraw";
constexpr const char* kVertexTarget = "vs_5_0";
constexpr const char* kPixelTarget = "ps_5_0";
// Without IEEE strictness the shaders allow refactoring and the stage pass differed from D3D9On12 by 1 in 4-8 pixels;
// with it, 0 (2026-12-08).
constexpr UINT kCompileFlags = D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_IEEE_STRICTNESS;

ConstantShape ShapeOf(const D3D11_SHADER_TYPE_DESC& type)
{
	if (type.Type != D3D_SVT_FLOAT)
		return ConstantShape::Other;

	if (type.Class == D3D_SVC_MATRIX_ROWS || type.Class == D3D_SVC_MATRIX_COLUMNS)
		return ConstantShape::Matrix;

	return type.Class == D3D_SVC_SCALAR || type.Class == D3D_SVC_VECTOR ? ConstantShape::Numeric : ConstantShape::Other;
}

bool IsKnownBuffer(const D3D11_SHADER_INPUT_BIND_DESC& bind)
{
	return (strcmp(bind.Name, kGlobals) == 0 && bind.BindPoint == 0) ||
		(strcmp(bind.Name, kLinkBuffer) == 0 && bind.BindPoint == kLinkRegister);
}

SamplerBinding& SamplerNamed(std::vector<SamplerBinding>& samplers, const char* name)
{
	for (SamplerBinding& sampler : samplers)
	{
		if (sampler.name == name)
			return sampler;
	}

	samplers.push_back({ name, EffectProgram::kMostSlots, EffectProgram::kMostSlots, {} });
	return samplers.back();
}

void ReadConstants(ID3D11ShaderReflection* reflection, StageProgram& stage)
{
	ID3D11ShaderReflectionConstantBuffer* globals = reflection->GetConstantBufferByName(kGlobals);
	D3D11_SHADER_BUFFER_DESC buffer = {};
	if (globals == nullptr || FAILED(globals->GetDesc(&buffer)))
		return;

	stage.constantBytes = buffer.Size;
	for (UINT index = 0; index < buffer.Variables; ++index)
	{
		ID3D11ShaderReflectionVariable* variable = globals->GetVariableByIndex(index);
		D3D11_SHADER_VARIABLE_DESC desc = {};
		D3D11_SHADER_TYPE_DESC type = {};
		if (FAILED(variable->GetDesc(&desc)) || (desc.uFlags & D3D_SVF_USED) == 0 || FAILED(variable->GetType()->GetDesc(&type)))
			continue;

		stage.constants.push_back({ desc.Name, desc.StartOffset, desc.Size, ShapeOf(type), type.Rows, type.Columns, type.Elements });
	}
}

}

bool EffectProgram::Build(const EffectSources::Record& record, const char* technique, bool pretransformed, char* status,
	size_t capacity, uint32_t passIndex)
{
	const std::string code = StripComments(record.source);
	PassEntries pass;
	if (!FindPass(code, technique, pass, passIndex))
	{
		sprintf_s(status, capacity, "technique %s pass %u is not in the effect's source", technique, passIndex);
		return false;
	}

	std::string link;
	const char* refusal = BuildLink(code, pass, pretransformed, link);
	if (refusal != nullptr)
	{
		sprintf_s(status, capacity, "%s: %s", technique, refusal);
		return false;
	}

	m_registers = FindConstantRegisters(code);
	const std::string program = StripConstantRegisters(record.source) + link;
	return Compile(program, record, kLinkVertexEntry, kVertexTarget, m_vertex, status, capacity) &&
		Compile(program, record, kLinkPixelEntry, kPixelTarget, m_pixel, status, capacity) &&
		Reflect(m_vertex, false, code, status, capacity) && Reflect(m_pixel, true, code, status, capacity);
}

bool EffectProgram::Compile(const std::string& program, const EffectSources::Record& record, const char* entry,
	const char* target, StageProgram& stage, char* status, size_t capacity)
{
	const HlslCompiler::CompileFn compile = HlslCompiler::Compile();
	if (compile == nullptr)
	{
		sprintf_s(status, capacity, "no d3dcompiler on this system");
		return false;
	}

	std::vector<D3D_SHADER_MACRO> macros;
	for (const auto& define : record.defines)
		macros.push_back({ define.first.c_str(), define.second.c_str() });

	macros.push_back({ nullptr, nullptr });

	ComRef<ID3DBlob> errors;
	const HRESULT result = compile(program.data(), program.size(), "effect", macros.data(), nullptr, entry, target,
		kCompileFlags, 0, stage.code.Out(), errors.Out());
	if (SUCCEEDED(result))
		return true;

	const std::string message = errors ? FirstCompilerError(static_cast<const char*>(errors->GetBufferPointer())) : "no message";
	sprintf_s(status, capacity, "%s did not compile: %.200s", entry, message.c_str());
	return false;
}

bool EffectProgram::Reflect(StageProgram& stage, bool pixel, const std::string& code, char* status, size_t capacity)
{
	const HlslCompiler::ReflectFn reflect = HlslCompiler::Reflect();
	ComRef<ID3D11ShaderReflection> reflection;
	if (reflect == nullptr || FAILED(reflect(stage.code->GetBufferPointer(), stage.code->GetBufferSize(),
		__uuidof(ID3D11ShaderReflection), reflection.OutVoid())))
	{
		sprintf_s(status, capacity, "the compiled shader could not be reflected");
		return false;
	}

	D3D11_SHADER_DESC desc = {};
	reflection->GetDesc(&desc);
	for (UINT index = 0; index < desc.BoundResources; ++index)
	{
		D3D11_SHADER_INPUT_BIND_DESC bind = {};
		reflection->GetResourceBindingDesc(index, &bind);
		if (bind.Type == D3D_SIT_CBUFFER && IsKnownBuffer(bind))
			continue;

		const bool sampled = bind.Type == D3D_SIT_TEXTURE || bind.Type == D3D_SIT_SAMPLER;
		if (!pixel || !sampled || bind.BindPoint >= kMostSlots)
		{
			sprintf_s(status, capacity, "the %s shader binds %s, which the replay does not provide", pixel ? "pixel" : "vertex",
				bind.Name);
			return false;
		}

		SamplerBinding& sampler = SamplerNamed(m_samplers, bind.Name);
		(bind.Type == D3D_SIT_TEXTURE ? sampler.textureSlot : sampler.samplerSlot) = bind.BindPoint;
	}

	for (SamplerBinding& sampler : m_samplers)
		FindSampler(code, sampler.name, sampler.spec);

	ReadConstants(reflection.Get(), stage);
	return true;
}

}
