#include "D3D9/Batch2D/SpriteBatcher.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

namespace {

constexpr size_t kBatcherDevice = 0x04;
constexpr size_t kDeviceInterface = 0x04;
constexpr size_t kBatcherStream = 0x10;
constexpr size_t kBatcherCurrent = 0x38;
constexpr size_t kStreamPrimitives = 0x50;
constexpr size_t kStreamIndices = 0x54;
constexpr size_t kStreamVertices = 0x58;
constexpr size_t kStreamStride = 0x5c;
constexpr size_t kBindingEffect = 0x04;
constexpr size_t kBindingTechnique = 0x08;
constexpr uint16_t kNoBinding = 0;
constexpr uint8_t kDefaultFilter = 1;
constexpr uint8_t kFilterEntries = 6;
constexpr size_t kFilterEntrySize = 8;
constexpr size_t kFilterMagnification = 4;
static_assert(sizeof(Batch2D::GameBlend) == 0x1c, "a blend record is 0x1c bytes");

template <typename T>
bool ReadAt(uintptr_t address, T& value)
{
	return TryReadMemory(&value, reinterpret_cast<const void*>(address), sizeof(value));
}

uintptr_t Game(uintptr_t rva)
{
	return GetGameBaseAddress() + rva;
}

bool ReadBatcher(uintptr_t& batcher)
{
	return ReadAt(Game(GameOffsets::kSpriteBatcher), batcher) && batcher != 0;
}

}

bool SpriteBatcher::ReadCurrent(BatchState& state, uint32_t& primitives)
{
	uintptr_t batcher = 0;
	uintptr_t stream = 0;
	uintptr_t current = 0;

	return ReadBatcher(batcher) && ReadAt(batcher + kBatcherStream, stream) && stream != 0 &&
		ReadAt(stream + kStreamPrimitives, primitives) && ReadAt(batcher + kBatcherCurrent, current) && current != 0 &&
		ReadAt(current, state);
}

bool SpriteBatcher::ReadStreamStride(const void* stream, uint32_t& stride)
{
	return stream != nullptr && ReadAt(reinterpret_cast<uintptr_t>(stream) + kStreamStride, stride);
}

const void* SpriteBatcher::CurrentStream()
{
	uintptr_t batcher = 0;
	uintptr_t stream = 0;
	return ReadBatcher(batcher) && ReadAt(batcher + kBatcherStream, stream) ? reinterpret_cast<const void*>(stream) : nullptr;
}

bool SpriteBatcher::ReadStreamCounts(const void* stream, Batch2D::StreamCounts& counts)
{
	const uintptr_t address = reinterpret_cast<uintptr_t>(stream);
	return stream != nullptr && ReadAt(address + kStreamVertices, counts.vertices) && ReadAt(address + kStreamIndices, counts.indices);
}

IDirect3DDevice9* SpriteBatcher::Device()
{
	uintptr_t batcher = 0;
	uintptr_t holder = 0;
	IDirect3DDevice9* device = nullptr;

	if (!ReadBatcher(batcher) || !ReadAt(batcher + kBatcherDevice, holder))
		return nullptr;

	return ReadAt(holder + kDeviceInterface, device) ? device : nullptr;
}

bool SpriteBatcher::ReadEffect(uint16_t binding, const void*& effect, const void*& technique)
{
	uintptr_t list[2] = {};
	uintptr_t record = 0;
	uintptr_t holder = 0;

	if (binding == kNoBinding || !ReadAt(Game(GameOffsets::kEffectBindings), list))
		return false;

	if (binding >= (list[1] - list[0]) / sizeof(uint32_t) || !ReadAt(list[0] + binding * sizeof(uint32_t), record) ||
		record == 0)
		return false;

	return ReadAt(record + kBindingEffect, holder) && holder != 0 && ReadAt(holder, effect) && effect != nullptr &&
		ReadAt(record + kBindingTechnique, technique);
}

bool SpriteBatcher::ReadBlend(uint8_t index, Batch2D::GameBlend& blend)
{
	if (index < Batch2D::kFirstGameBlend || index > Batch2D::kLastGameBlend)
		return false;

	return ReadAt(Game(GameOffsets::kSpriteBlendTable) + index * sizeof(Batch2D::GameBlend), blend);
}

uint32_t SpriteBatcher::ReadMagnification(uint8_t index)
{
	const uint8_t entry = index == 0 || index >= kFilterEntries ? kDefaultFilter : index;
	uint32_t magnification = 0;

	ReadAt(Game(GameOffsets::kSpriteFilterTable) + entry * kFilterEntrySize + kFilterMagnification, magnification);
	return magnification;
}
