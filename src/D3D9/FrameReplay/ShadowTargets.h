#pragma once

#include "Core/ComRef.h"
#include "D3D9/FrameReplay/FrameCommands.h"

#include <d3d12.h>
#include <d3d9.h>
#include <d3d9on12.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace FrameReplay
{
	struct Shadow
	{
		ComRef<IDirect3DSurface9> surface;
		ComRef<ID3D12Resource> resource;
		D3D12_RESOURCE_STATES state;
		D3DSURFACE_DESC desc;
		bool depth;
		uint32_t usedTick = 0;
		uint32_t seenTick = 0;
		bool keepsContent = false;
		ComRef<ID3D12Resource> scratch;
	};

	class ShadowTargets
	{
	public:
		void Attach(IDirect3DDevice9On12* on12, ID3D12Device* device, FrameCommands* commands, FrameCommands* setup);
		Shadow* Adopt(IDirect3DSurface9* surface, char* reason, size_t capacity);
		bool Resync(IDirect3DSurface9* surface, char* reason, size_t capacity);
		void Transition(Shadow& shadow, D3D12_RESOURCE_STATES state);
		void RestAll();
		void BeginTick() { ++m_tick; }
		void NoteFirstUse(Shadow& shadow, bool overwrites);
		bool IsKeptThisTick(const Shadow& shadow) const;
		int CountDroppedByGame() const;
		std::vector<std::unique_ptr<Shadow>> TakeDropped(uint32_t idleTicks);
		bool PrepareScratch(Shadow& shadow);
		bool RefreshKept(char* reason, size_t capacity);
		Shadow* Find(IDirect3DSurface9* surface);
		const std::vector<std::unique_ptr<Shadow>>& All() const { return m_shadows; }
		void Clear();

	private:
		static bool DroppedByGame(const Shadow& shadow);
		void Move(ID3D12GraphicsCommandList* list, Shadow& shadow, D3D12_RESOURCE_STATES state);
		bool CreateNative(Shadow& shadow, char* reason, size_t capacity);
		bool CopyFromGame(Shadow& shadow, char* reason, size_t capacity);
		bool CommandsReady(char* reason, size_t capacity);
		void RecordCopy(ID3D12GraphicsCommandList* list, Shadow& shadow, ID3D12Resource* game);

		IDirect3DDevice9On12* m_on12 = nullptr;
		ID3D12Device* m_device = nullptr;
		FrameCommands* m_commands = nullptr;
		FrameCommands* m_setup = nullptr;
		uint32_t m_tick = 0;
		std::vector<std::unique_ptr<Shadow>> m_shadows;
	};
}
