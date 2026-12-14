#include "D3D9/Batch2D/ConstantPacking.h"

#include <cstring>

namespace Batch2D {

namespace {

constexpr uint32_t kRegisterBytes = 16;
constexpr uint32_t kFloatBytes = sizeof(float);
constexpr uint32_t kMatrixSide = 4;
constexpr uint32_t kVertexShaderRegisters = 256;
constexpr uint32_t kRegisterFloats = kRegisterBytes / kFloatBytes;
constexpr uint32_t kMostFloats = kVertexShaderRegisters * kRegisterFloats;

const char* PackMatrix(const ConstantSlot& slot, IParameterSource& source, uint8_t* buffer, uint32_t capacity)
{
	if (slot.rows != kMatrixSide || slot.columns != kMatrixSide || slot.elements != 0)
		return "only single 4x4 matrices are packed";

	if (slot.offset + kMatrixFloats * kFloatBytes > capacity)
		return "it does not fit the constant buffer";

	float values[kMatrixFloats] = {};
	if (!source.Matrix(slot.name.c_str(), values))
		return "the effect has no such parameter";

	memcpy(buffer + slot.offset, values, sizeof(values));
	return nullptr;
}

const char* PackNumeric(const ConstantSlot& slot, IParameterSource& source, uint8_t* buffer, uint32_t capacity)
{
	const uint32_t elements = slot.elements == 0 ? 1 : slot.elements;
	const uint32_t count = elements * slot.columns;
	if (slot.rows != 1 || slot.columns == 0 || count > kMostFloats)
		return "only scalars, vectors and arrays of them are packed";

	if (slot.offset + (elements - 1) * kRegisterBytes + slot.columns * kFloatBytes > capacity)
		return "it does not fit the constant buffer";

	if (slot.columns == kRegisterFloats)
	{
		return source.Floats(slot.name.c_str(), reinterpret_cast<float*>(buffer + slot.offset), count) ? nullptr :
			"the effect has no such parameter";
	}

	float values[kMostFloats];
	if (!source.Floats(slot.name.c_str(), values, count))
		return "the effect has no such parameter";

	for (uint32_t element = 0; element < elements; ++element)
		memcpy(buffer + slot.offset + element * kRegisterBytes, values + element * slot.columns, slot.columns * kFloatBytes);

	return nullptr;
}

const char* Pack(const ConstantSlot& slot, IParameterSource& source, uint8_t* buffer, uint32_t capacity)
{
	if (slot.shape == ConstantShape::Matrix)
		return PackMatrix(slot, source, buffer, capacity);

	if (slot.shape == ConstantShape::Numeric)
		return PackNumeric(slot, source, buffer, capacity);

	return "its type is not a float";
}

}

const char* PackConstants(const std::vector<ConstantSlot>& slots, IParameterSource& source, uint8_t* buffer, uint32_t capacity,
	std::string& culprit)
{
	for (const ConstantSlot& slot : slots)
	{
		const char* refusal = Pack(slot, source, buffer, capacity);
		if (refusal == nullptr)
			continue;

		culprit = slot.name;
		return refusal;
	}

	return nullptr;
}

}
