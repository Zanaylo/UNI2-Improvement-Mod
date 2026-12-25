#pragma once

#include "D3D9/Device11/AddressMap.h"
#include "D3D9/Device11/CommandList.h"
#include "D3D9/Device11/Context.h"
#include "D3D9/Device11/DepthAreaClear.h"
#include "D3D9/Device11/Descriptors.h"
#include "D3D9/Device11/RootSignature.h"
#include "D3D9/Device11/ShaderUsage.h"
#include "D3D9/Device11/StreamRing.h"

namespace Device11
{
	class CommandPlayer
	{
	public:
		CommandPlayer(Context& context, const AddressMap& addresses);

		void Play(const CommandList& list);
		void Finish();

	private:
		static constexpr UINT kStages = 2;
		static constexpr UINT kMostRootWords = 64;

		struct Argument
		{
			D3D12_GPU_VIRTUAL_ADDRESS address;
			const Descriptor* table;
			uint32_t words[kMostRootWords];
			UINT revision;
		};

		struct BoundConstants
		{
			UINT parameter;
			UINT revision;
			UINT bytes;
			UINT epoch;
		};

		struct Stage
		{
			ShaderUsage usage;
			BoundConstants constants[kConstantSlots];
			ID3D11ShaderResourceView* textures[kTextureSlots];
			ID3D11SamplerState* samplers[kSamplerSlots];
			uint32_t boundTextures;
		};

		void Start();
		void Run(const CommandList& list, const Command& command);
		void SetArgument(UINT parameter, D3D12_GPU_VIRTUAL_ADDRESS address, const Descriptor* table);
		void SetConstants(const CommandList& list, const ConstantArgs& args);
		void SetLayout(const RootSignature* layout);
		void SetPipeline(const Pipeline* pipeline);
		void SetTargets(const TargetArgs& targets);
		void ClearColour(const CommandList& list, const ClearColourArgs& args);
		void ClearDepth(const CommandList& list, const ClearDepthArgs& args);
		void Upload(const UploadArgs& args);

		bool PrepareDraw(bool indexed);
		void BindFixedState();
		void BindArguments();
		void BindConstants(UINT stage, const RootParameter& parameter, UINT index);
		void BindTable(UINT stage, const RootParameter& parameter, const Descriptor* table);
		void BindTexture(UINT stage, UINT slot, ID3D11ShaderResourceView* view);
		void BindSampler(UINT stage, UINT slot, ID3D11SamplerState* sampler);
		void UnbindTextures();
		bool BindGeometry(bool indexed);
		bool Locate(D3D12_GPU_VIRTUAL_ADDRESS address, UINT bytes, ID3D11Buffer*& buffer, UINT& offset);
		UINT StreamedBytes(D3D12_GPU_VIRTUAL_ADDRESS address, UINT bytes) const;

		Context& m_context;
		const AddressMap& m_addresses;
		ID3D11DeviceContext4* m_immediate;
		StreamRing m_geometry;
		StreamRing m_constants;
		DepthAreaClear m_depthAreas;

		const RootSignature* m_layout = nullptr;
		const Pipeline* m_pipeline = nullptr;
		Argument m_arguments[RootSignature::kMostParameters] = {};
		Stage m_stages[kStages] = {};
		UINT m_revision = 0;
		TargetArgs m_targets = {};
		D3D12_VIEWPORT m_viewport = {};
		D3D12_RECT m_scissor = {};
		D3D12_PRIMITIVE_TOPOLOGY m_topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
		D3D12_VERTEX_BUFFER_VIEW m_vertices[kMostVertexBuffers] = {};
		D3D12_INDEX_BUFFER_VIEW m_indices = {};
		float m_blendFactor[4] = {};
		UINT m_stencilRef = 0;
		bool m_fixedDirty = true;
		bool m_geometryDirty = true;
		UINT m_geometryEpoch = 0;
	};
}
