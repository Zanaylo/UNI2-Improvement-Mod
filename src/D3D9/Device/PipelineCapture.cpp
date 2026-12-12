#include "D3D9/Device/PipelineCapture.h"

#include "Core/logger.h"
#include "Core/ModuleName.h"
#include "Core/utils.h"
#include "D3D9/Device/PipelineStream.h"
#include "Hooks/GameHook.h"

#include <intrin.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {

constexpr const char* kCaptureVariable = "UNI2_IM_PSO_CAPTURE";
constexpr int kCreateGraphicsPipelineStateSlot = 10;
constexpr int kCreatePipelineStateSlot = 47;
constexpr long kMostCaptures = 400;
constexpr size_t kLayoutText = 512;

using CreateGraphicsPipelineStateFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*,
	REFIID, void**);
using CreatePipelineStateFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID,
	void**);

GameHook<CreateGraphicsPipelineStateFn> g_graphicsHook("ID3D12Device::CreateGraphicsPipelineState");
GameHook<CreatePipelineStateFn> g_streamHook("ID3D12Device2::CreatePipelineState");
long g_captured = 0;
long g_unread = 0;

bool Asked()
{
	char value[8] = {};
	return GetEnvironmentVariableA(kCaptureVariable, value, sizeof(value)) > 0 && value[0] == '1';
}

void WriteBlob(long index, const char* stage, const D3D12_SHADER_BYTECODE& code)
{
	if (code.pShaderBytecode == nullptr || code.BytecodeLength == 0)
		return;

	char leaf[64] = {};
	sprintf_s(leaf, "pso-%03ld-%s.dxbc", index, stage);
	FILE* file = nullptr;
	if (fopen_s(&file, GetModRootPath(leaf).c_str(), "wb") != 0 || file == nullptr)
		return;

	fwrite(code.pShaderBytecode, 1, code.BytecodeLength, file);
	fclose(file);
}

void DescribeLayout(const D3D12_INPUT_LAYOUT_DESC& layout, char* text, size_t capacity)
{
	text[0] = '\0';
	for (UINT i = 0; i < layout.NumElements; ++i)
	{
		const D3D12_INPUT_ELEMENT_DESC& element = layout.pInputElementDescs[i];
		char part[64] = {};
		sprintf_s(part, "%s%u/%d@%u ", element.SemanticName, element.SemanticIndex, element.Format, element.AlignedByteOffset);
		strcat_s(text, capacity, part);
	}
}

void Record(const PipelineStream::PipelineView& view, const void* caller)
{
	const long index = InterlockedIncrement(&g_captured) - 1;
	if (index >= kMostCaptures)
		return;

	char layout[kLayoutText] = {};
	DescribeLayout(view.layout, layout, sizeof(layout));
	LOG("[PSO] %03ld from %s: samples %u, target %d, depth %d, vs %u bytes, ps %u bytes, layout %s", index,
		ModuleNameOf(caller).c_str(), view.samples.Count, view.targetFormat, view.depthFormat,
		static_cast<unsigned>(view.vertex.BytecodeLength), static_cast<unsigned>(view.pixel.BytecodeLength), layout);
	WriteBlob(index, "vs", view.vertex);
	WriteBlob(index, "ps", view.pixel);
}

HRESULT STDMETHODCALLTYPE HookedCreateGraphicsPipelineState(ID3D12Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,
	REFIID riid, void** state)
{
	const HRESULT result = g_graphicsHook.Original()(device, desc, riid, state);
	if (SUCCEEDED(result) && desc != nullptr)
		Record(PipelineStream::FromGraphicsDesc(*desc), _ReturnAddress());

	return result;
}

HRESULT STDMETHODCALLTYPE HookedCreatePipelineState(ID3D12Device2* device, const D3D12_PIPELINE_STATE_STREAM_DESC* desc,
	REFIID riid, void** state)
{
	const HRESULT result = g_streamHook.Original()(device, desc, riid, state);
	if (FAILED(result) || desc == nullptr)
		return result;

	PipelineStream::PipelineView view;
	if (PipelineStream::FromStream(*desc, view))
		Record(view, _ReturnAddress());
	else if (InterlockedIncrement(&g_unread) == 1)
		LOG("[PSO] a pipeline stream from %s has a subobject the reader does not know", ModuleNameOf(_ReturnAddress()).c_str());

	return result;
}

}

void PipelineCapture::Install(ID3D12Device* device)
{
	if (device == nullptr || !Asked())
		return;

	void** vtable = *reinterpret_cast<void***>(device);
	LOG("[PSO] capture asked: CreateGraphicsPipelineState in %s, CreatePipelineState in %s",
		ModuleNameOf(vtable[kCreateGraphicsPipelineStateSlot]).c_str(), ModuleNameOf(vtable[kCreatePipelineStateSlot]).c_str());
	g_graphicsHook.Install(vtable[kCreateGraphicsPipelineStateSlot], &HookedCreateGraphicsPipelineState);

	ID3D12Device2* stream = nullptr;
	if (FAILED(device->QueryInterface(__uuidof(ID3D12Device2), reinterpret_cast<void**>(&stream))))
		return;

	stream->Release();
	g_streamHook.Install(vtable[kCreatePipelineStateSlot], &HookedCreatePipelineState);
}
