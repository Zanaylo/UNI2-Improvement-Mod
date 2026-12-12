#pragma once

#include <d3d12.h>

namespace PipelineStream
{
	struct PipelineView
	{
		D3D12_SHADER_BYTECODE vertex = {};
		D3D12_SHADER_BYTECODE pixel = {};
		D3D12_INPUT_LAYOUT_DESC layout = {};
		DXGI_SAMPLE_DESC samples = { 1, 0 };
		DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
		DXGI_FORMAT targetFormat = DXGI_FORMAT_UNKNOWN;
	};

	PipelineView FromGraphicsDesc(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc);
	bool FromStream(const D3D12_PIPELINE_STATE_STREAM_DESC& desc, PipelineView& view);
}
