#include "D3D9/Device11/CommandPlayer.h"

#include "D3D9/Device11/Pipeline.h"
#include "D3D9/Device11/QueryHeap.h"
#include "D3D9/Device11/Resource.h"

#include <algorithm>
#include <cstring>

namespace Device11 {

namespace {

constexpr UINT kVertexStage = 0;
constexpr UINT kPixelStage = 1;
constexpr UINT kGeometryBytes = 16u << 20;
constexpr UINT kGeometryAlignment = 16;
constexpr UINT kConstantBytes = 4u << 20;
constexpr UINT kConstantAlignment = 256;
constexpr UINT kConstantRegister = 16;
constexpr UINT kNoParameter = UINT_MAX;

UINT BytesPerIndex(DXGI_FORMAT format)
{
	return format == DXGI_FORMAT_R32_UINT ? sizeof(uint32_t) : sizeof(uint16_t);
}

}

CommandPlayer::CommandPlayer(Context& context, const AddressMap& addresses)
	: m_context(context), m_addresses(addresses), m_immediate(context.immediate.Get()),
	m_geometry(context, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER, kGeometryBytes, kGeometryAlignment),
	m_constants(context, D3D11_BIND_CONSTANT_BUFFER, kConstantBytes, kConstantAlignment)
{
}

void CommandPlayer::Play(const CommandList& list)
{
	Start();
	for (const Command& command : list.Commands())
		Run(list, command);
}

void CommandPlayer::Finish()
{
	m_immediate->ClearState();
}

void CommandPlayer::Start()
{
	m_immediate->ClearState();
	m_layout = nullptr;
	m_pipeline = nullptr;
	m_targets = {};
	m_viewport = {};
	m_scissor = {};
	m_topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_indices = {};
	m_stencilRef = 0;
	m_fixedDirty = true;
	m_geometryDirty = true;
	for (D3D12_VERTEX_BUFFER_VIEW& view : m_vertices)
		view = {};

	for (float& factor : m_blendFactor)
		factor = 1.0f;

	for (Stage& stage : m_stages)
	{
		stage = {};
		for (BoundConstants& bound : stage.constants)
			bound.parameter = kNoParameter;
	}
}

void CommandPlayer::Run(const CommandList& list, const Command& command)
{
	switch (command.kind)
	{
	case CommandKind::CopyResource:
		m_immediate->CopyResource(command.copy.to->Texture(), command.copy.from->Texture());
		return;
	case CommandKind::Upload:
		Upload(command.upload);
		return;
	case CommandKind::Readback:
		command.readback.to->ReadTextureLater(command.readback.from->Texture(), command.readback.level, command.readback.shape);
		return;
	case CommandKind::Resolve:
		m_immediate->ResolveSubresource(command.resolve.to->Texture(), command.resolve.toLevel, command.resolve.from->Texture(),
			command.resolve.fromLevel, command.resolve.format);
		return;
	case CommandKind::ClearColour:
		ClearColour(list, command.clearColour);
		return;
	case CommandKind::ClearDepth:
		ClearDepth(list, command.clearDepth);
		return;
	case CommandKind::RootLayout:
		SetLayout(command.layout);
		return;
	case CommandKind::RootTable:
		SetArgument(command.table.parameter, 0, DescriptorAt(command.table.table));
		return;
	case CommandKind::RootBuffer:
		SetArgument(command.buffer.parameter, command.buffer.address, nullptr);
		return;
	case CommandKind::RootConstants:
		SetConstants(list, command.constants);
		return;
	case CommandKind::Pipeline:
		SetPipeline(command.pipeline);
		return;
	case CommandKind::Targets:
		SetTargets(command.targets);
		return;
	case CommandKind::Viewport:
		m_viewport = command.viewport;
		m_fixedDirty = true;
		return;
	case CommandKind::Scissor:
		m_scissor = command.scissor;
		m_fixedDirty = true;
		return;
	case CommandKind::Topology:
		m_topology = command.topology;
		m_fixedDirty = true;
		return;
	case CommandKind::VertexBuffer:
		m_vertices[command.vertices.slot] = command.vertices.view;
		m_geometryDirty = true;
		return;
	case CommandKind::IndexBuffer:
		m_indices = command.indices;
		m_geometryDirty = true;
		return;
	case CommandKind::BlendFactor:
		memcpy(m_blendFactor, command.blendFactor, sizeof(m_blendFactor));
		m_fixedDirty = true;
		return;
	case CommandKind::StencilRef:
		m_stencilRef = command.stencilRef;
		m_fixedDirty = true;
		return;
	case CommandKind::Draw:
		if (PrepareDraw(false))
			m_immediate->DrawInstanced(command.draw.count, command.draw.instances, command.draw.first, command.draw.firstInstance);
		return;
	case CommandKind::DrawIndexed:
		if (PrepareDraw(true))
			m_immediate->DrawIndexedInstanced(command.draw.count, command.draw.instances, command.draw.first, command.draw.baseVertex,
				command.draw.firstInstance);
		return;
	case CommandKind::Stamp:
		if (ID3D11Query* const stamp = command.stamp.heap->Stamp(command.stamp.index))
			m_immediate->End(stamp);
		return;
	case CommandKind::ReadStamps:
		command.readStamps.to->ReadStampsLater(*command.readStamps.heap, command.readStamps.first, command.readStamps.count,
			command.readStamps.offset);
		return;
	}
}

void CommandPlayer::SetArgument(UINT parameter, D3D12_GPU_VIRTUAL_ADDRESS address, const Descriptor* table)
{
	if (parameter >= RootSignature::kMostParameters)
		return;

	Argument& kept = m_arguments[parameter];
	kept.address = address;
	kept.table = table;
	kept.revision = ++m_revision;
}

void CommandPlayer::SetConstants(const CommandList& list, const ConstantArgs& args)
{
	if (args.parameter >= RootSignature::kMostParameters || args.offset + args.words > kMostRootWords)
		return;

	Argument& kept = m_arguments[args.parameter];
	memcpy(kept.words + args.offset, list.Words(args.firstWord), args.words * sizeof(uint32_t));
	kept.revision = ++m_revision;
}

void CommandPlayer::SetLayout(const RootSignature* layout)
{
	if (layout == m_layout)
		return;

	m_layout = layout;
	for (Argument& argument : m_arguments)
	{
		argument.address = 0;
		argument.table = nullptr;
		argument.revision = ++m_revision;
	}
}

void CommandPlayer::SetPipeline(const Pipeline* pipeline)
{
	if (pipeline == m_pipeline)
		return;

	m_pipeline = pipeline;
	m_fixedDirty = true;
	if (pipeline == nullptr)
		return;

	m_stages[kVertexStage].usage = pipeline->VertexUsage();
	m_stages[kPixelStage].usage = pipeline->PixelUsage();
}

void CommandPlayer::SetTargets(const TargetArgs& targets)
{
	if (memcmp(&targets, &m_targets, sizeof(targets)) == 0)
		return;

	m_targets = targets;
	UnbindTextures();
	m_immediate->OMSetRenderTargets(m_targets.count, m_targets.targets, m_targets.depth);
}

void CommandPlayer::ClearColour(const CommandList& list, const ClearColourArgs& args)
{
	if (args.target == nullptr)
		return;

	if (args.areas == kEveryArea)
	{
		m_immediate->ClearRenderTargetView(args.target, args.colour);
		return;
	}

	m_immediate->ClearView(args.target, args.colour, list.Areas(args.firstArea), args.areas);
}

void CommandPlayer::ClearDepth(const CommandList& list, const ClearDepthArgs& args)
{
	if (args.target == nullptr)
		return;

	if (args.areas == kEveryArea)
	{
		m_immediate->ClearDepthStencilView(args.target, args.flags, args.depth, args.stencil);
		return;
	}

	if (!m_depthAreas.Draw(m_context, args.target, args.flags, args.depth, args.stencil, list.Areas(args.firstArea), args.areas))
		NoteUnsupported("a depth clear of part of the target");

	m_immediate->OMSetRenderTargets(m_targets.count, m_targets.targets, m_targets.depth);
	m_fixedDirty = true;
}

void CommandPlayer::Upload(const UploadArgs& args)
{
	const uint8_t* const pixels = args.from->Bytes() + args.shape.Offset;
	args.to->Fill(args.level, args.x, args.y, args.shape.Footprint, pixels);
}

bool CommandPlayer::PrepareDraw(bool indexed)
{
	if (m_pipeline == nullptr || m_layout == nullptr || !BindGeometry(indexed))
		return false;

	if (m_fixedDirty)
		BindFixedState();

	BindArguments();
	return true;
}

void CommandPlayer::BindFixedState()
{
	m_fixedDirty = false;
	m_pipeline->Bind(m_immediate, m_blendFactor, m_stencilRef);
	m_immediate->IASetPrimitiveTopology(m_topology);
	m_immediate->RSSetViewports(1, reinterpret_cast<const D3D11_VIEWPORT*>(&m_viewport));
	m_immediate->RSSetScissorRects(1, &m_scissor);
}

void CommandPlayer::BindArguments()
{
	UINT constantBytes = 0;
	for (const Stage& stage : m_stages)
	{
		for (const uint32_t bytes : stage.usage.constantBytes)
			constantBytes += m_constants.Aligned(bytes);
	}

	if (constantBytes > 0)
		m_constants.Prepare(constantBytes);

	const std::vector<RootParameter>& parameters = m_layout->Parameters();
	for (UINT index = 0; index < parameters.size(); ++index)
	{
		const RootParameter& parameter = parameters[index];
		const bool visible[kStages] = { parameter.vertex, parameter.pixel };
		for (UINT stage = 0; stage < kStages; ++stage)
		{
			if (!visible[stage])
				continue;

			if (parameter.type == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)
				BindTable(stage, parameter, m_arguments[index].table);
			else
				BindConstants(stage, parameter, index);
		}
	}

	for (const FixedSampler& sampler : m_layout->Samplers())
	{
		BindSampler(kVertexStage, sampler.shaderRegister, sampler.state.Get());
		BindSampler(kPixelStage, sampler.shaderRegister, sampler.state.Get());
	}
}

void CommandPlayer::BindConstants(UINT stage, const RootParameter& parameter, UINT index)
{
	const UINT slot = parameter.shaderRegister;
	const UINT bytes = slot < kConstantSlots ? m_stages[stage].usage.constantBytes[slot] : 0;
	if (bytes == 0)
		return;

	const Argument& argument = m_arguments[index];
	BoundConstants& bound = m_stages[stage].constants[slot];
	if (bound.parameter == index && bound.revision == argument.revision && bound.bytes >= bytes && bound.epoch == m_constants.Epoch())
		return;

	const void* data = argument.words;
	UINT available = sizeof(argument.words);
	if (parameter.type == D3D12_ROOT_PARAMETER_TYPE_CBV)
	{
		uint64_t at = 0;
		const Resource* const resource = m_addresses.Find(argument.address, at);
		if (resource == nullptr)
			return;

		data = resource->Bytes() + at;
		available = static_cast<UINT>((std::min)(resource->ByteCount() - at, static_cast<uint64_t>(bytes)));
	}

	UINT offset = 0;
	const UINT reserved = m_constants.Aligned(bytes);
	if (!m_constants.Write(data, (std::min)(available, bytes), reserved, offset))
		return;

	bound = { index, argument.revision, bytes, m_constants.Epoch() };
	ID3D11Buffer* const buffer = m_constants.Buffer();
	const UINT first = offset / kConstantRegister;
	const UINT count = reserved / kConstantRegister;
	if (stage == kVertexStage)
		m_immediate->VSSetConstantBuffers1(slot, 1, &buffer, &first, &count);
	else
		m_immediate->PSSetConstantBuffers1(slot, 1, &buffer, &first, &count);
}

void CommandPlayer::BindTable(UINT stage, const RootParameter& parameter, const Descriptor* table)
{
	if (table == nullptr)
		return;

	const ShaderUsage& usage = m_stages[stage].usage;
	for (const TableRange& range : parameter.ranges)
	{
		const bool samplers = range.type == D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
		const UINT most = samplers ? kSamplerSlots : kTextureSlots;
		const uint32_t used = samplers ? usage.samplers : usage.textures;
		for (UINT index = 0; index < range.count && range.shaderRegister + index < most; ++index)
		{
			// Slots the shader does not declare can still hold a view of a texture that is already gone.
			const UINT slot = range.shaderRegister + index;
			if ((used & 1u << slot) == 0)
				continue;

			const Descriptor& descriptor = table[range.offset + index];
			if (samplers)
				BindSampler(stage, slot, descriptor.sampler);
			else
				BindTexture(stage, slot, descriptor.texture);
		}
	}
}

void CommandPlayer::BindTexture(UINT stage, UINT slot, ID3D11ShaderResourceView* view)
{
	Stage& bound = m_stages[stage];
	if (bound.textures[slot] == view)
		return;

	bound.textures[slot] = view;
	bound.boundTextures |= 1u << slot;
	if (stage == kVertexStage)
		m_immediate->VSSetShaderResources(slot, 1, &view);
	else
		m_immediate->PSSetShaderResources(slot, 1, &view);
}

void CommandPlayer::BindSampler(UINT stage, UINT slot, ID3D11SamplerState* sampler)
{
	if (slot >= kSamplerSlots || m_stages[stage].samplers[slot] == sampler)
		return;

	m_stages[stage].samplers[slot] = sampler;
	if (stage == kVertexStage)
		m_immediate->VSSetSamplers(slot, 1, &sampler);
	else
		m_immediate->PSSetSamplers(slot, 1, &sampler);
}

void CommandPlayer::UnbindTextures()
{
	for (UINT stage = 0; stage < kStages; ++stage)
	{
		for (UINT slot = 0; slot < kTextureSlots; ++slot)
		{
			if ((m_stages[stage].boundTextures & 1u << slot) != 0)
				BindTexture(stage, slot, nullptr);
		}

		m_stages[stage].boundTextures = 0;
	}
}

UINT CommandPlayer::StreamedBytes(D3D12_GPU_VIRTUAL_ADDRESS address, UINT bytes) const
{
	uint64_t at = 0;
	const Resource* const resource = bytes > 0 ? m_addresses.Find(address, at) : nullptr;
	return resource != nullptr && resource->StaysMapped() ? m_geometry.Aligned(bytes) : 0;
}

bool CommandPlayer::BindGeometry(bool indexed)
{
	if (!m_geometryDirty && m_geometryEpoch == m_geometry.Epoch())
		return true;

	UINT streamed = StreamedBytes(m_indices.BufferLocation, m_indices.SizeInBytes);
	for (const D3D12_VERTEX_BUFFER_VIEW& view : m_vertices)
		streamed += StreamedBytes(view.BufferLocation, view.SizeInBytes);

	if (streamed > 0 && !m_geometry.Prepare(streamed))
		return false;

	for (UINT slot = 0; slot < kMostVertexBuffers; ++slot)
	{
		const D3D12_VERTEX_BUFFER_VIEW& view = m_vertices[slot];
		ID3D11Buffer* buffer = nullptr;
		UINT offset = 0;
		if (view.SizeInBytes > 0 && !Locate(view.BufferLocation, view.SizeInBytes, buffer, offset))
			return false;

		m_immediate->IASetVertexBuffers(slot, 1, &buffer, &view.StrideInBytes, &offset);
	}

	ID3D11Buffer* buffer = nullptr;
	UINT offset = 0;
	if (m_indices.SizeInBytes >= BytesPerIndex(m_indices.Format) &&
		!Locate(m_indices.BufferLocation, m_indices.SizeInBytes, buffer, offset))
		return false;

	if (indexed && buffer == nullptr)
		return false;

	if (buffer != nullptr)
		m_immediate->IASetIndexBuffer(buffer, m_indices.Format, offset);

	m_geometryDirty = false;
	m_geometryEpoch = m_geometry.Epoch();
	return true;
}

bool CommandPlayer::Locate(D3D12_GPU_VIRTUAL_ADDRESS address, UINT bytes, ID3D11Buffer*& buffer, UINT& offset)
{
	uint64_t at = 0;
	Resource* const resource = m_addresses.Find(address, at);
	if (resource == nullptr || at + bytes > resource->ByteCount())
		return false;

	if (!resource->StaysMapped())
	{
		buffer = resource->StaticCopy();
		offset = static_cast<UINT>(at);
		return buffer != nullptr;
	}

	if (!m_geometry.Write(resource->Bytes() + at, bytes, bytes, offset))
		return false;

	buffer = m_geometry.Buffer();
	return true;
}

}
