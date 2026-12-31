#pragma once

#include <cstddef>
#include <cstdint>

template <typename Value>
Value& FieldAt(void* object, size_t offset)
{
	return *reinterpret_cast<Value*>(static_cast<uint8_t*>(object) + offset);
}

template <typename Value>
const Value& FieldAt(const void* object, size_t offset)
{
	return *reinterpret_cast<const Value*>(static_cast<const uint8_t*>(object) + offset);
}
