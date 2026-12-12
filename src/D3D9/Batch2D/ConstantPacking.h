#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Batch2D
{
	enum class ConstantShape : unsigned char
	{
		Numeric,
		Matrix,
		Other,
	};

	struct ConstantSlot
	{
		std::string name;
		uint32_t offset;
		uint32_t size;
		ConstantShape shape;
		uint32_t rows;
		uint32_t columns;
		uint32_t elements;
	};

	class IParameterSource
	{
	public:
		virtual ~IParameterSource() = default;
		virtual bool Floats(const char* name, float* values, uint32_t count) = 0;
		virtual bool Matrix(const char* name, float* values) = 0;
	};

	constexpr uint32_t kMatrixFloats = 16;

	const char* PackConstants(const std::vector<ConstantSlot>& slots, IParameterSource& source, uint8_t* buffer, uint32_t capacity,
		std::string& culprit);
}
