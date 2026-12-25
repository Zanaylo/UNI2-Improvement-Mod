#include "D3D9/Device11/DepthAreaClear.h"

#include "D3D9/Post/HlslCompiler.h"

namespace Device11 {

namespace {

constexpr char kShader[] =
	"float4 main(uint id : SV_VertexID) : SV_Position"
	"{ return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1); }";
constexpr UINT kTriangle = 3;
constexpr UINT8 kEveryStencilBit = 0xFF;

}

bool DepthAreaClear::Prepare(ID3D11Device* device)
{
	if (m_tried)
		return m_shader && m_rasterizer;

	m_tried = true;
	const HlslCompiler::CompileFn compile = HlslCompiler::Compile();
	ComRef<ID3DBlob> code;
	ComRef<ID3DBlob> errors;
	if (compile == nullptr || FAILED(compile(kShader, sizeof(kShader) - 1, "DepthAreaClear", nullptr, nullptr, "main", "vs_5_0",
		0, 0, code.Out(), errors.Out())))
		return false;

	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	return SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_shader.Out())) &&
		SUCCEEDED(device->CreateRasterizerState(&rasterizer, m_rasterizer.Out()));
}

ID3D11DepthStencilState* DepthAreaClear::StateFor(ID3D11Device* device, UINT flags)
{
	ComRef<ID3D11DepthStencilState>& state = m_states[flags % kFlagCombinations];
	if (state)
		return state.Get();

	const D3D11_DEPTH_STENCILOP_DESC replace = { D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE,
		D3D11_COMPARISON_ALWAYS };
	D3D11_DEPTH_STENCIL_DESC desc = {};
	desc.DepthEnable = (flags & D3D12_CLEAR_FLAG_DEPTH) != 0;
	desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
	desc.StencilEnable = (flags & D3D12_CLEAR_FLAG_STENCIL) != 0;
	desc.StencilReadMask = kEveryStencilBit;
	desc.StencilWriteMask = kEveryStencilBit;
	desc.FrontFace = replace;
	desc.BackFace = replace;
	device->CreateDepthStencilState(&desc, state.Out());
	return state.Get();
}

bool DepthAreaClear::Draw(const Context& context, ID3D11DepthStencilView* target, UINT flags, float depth, UINT8 stencil,
	const D3D12_RECT* areas, UINT count)
{
	ID3D11DepthStencilState* const state = Prepare(context.device.Get()) ? StateFor(context.device.Get(), flags) : nullptr;
	if (state == nullptr)
		return false;

	ID3D11DeviceContext4* const immediate = context.immediate.Get();
	immediate->OMSetRenderTargets(0, nullptr, target);
	immediate->OMSetDepthStencilState(state, stencil);
	immediate->RSSetState(m_rasterizer.Get());
	immediate->IASetInputLayout(nullptr);
	immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	immediate->VSSetShader(m_shader.Get(), nullptr, 0);
	immediate->PSSetShader(nullptr, nullptr, 0);

	for (UINT index = 0; index < count; ++index)
	{
		const D3D12_RECT& area = areas[index];
		if (area.right <= area.left || area.bottom <= area.top)
			continue;

		const D3D11_VIEWPORT viewport = { static_cast<float>(area.left), static_cast<float>(area.top),
			static_cast<float>(area.right - area.left), static_cast<float>(area.bottom - area.top), depth, depth };
		immediate->RSSetViewports(1, &viewport);
		immediate->Draw(kTriangle, 0);
	}

	return true;
}

}
