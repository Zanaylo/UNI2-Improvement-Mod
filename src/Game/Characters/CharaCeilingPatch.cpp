#include "Game/Characters/CharaCeilingPatch.h"

#include <cstring>

namespace {

using CharaCeilingSites::Kind;
using CharaCeilingSites::Shape;
using CharaCeilingSites::Site;
using CharaCeilingSites::Table;

constexpr uint8_t kLea = 0x8d;
constexpr uint8_t kGroupImm32 = 0x81;
constexpr uint8_t kStoreImm8 = 0xc6;
constexpr uint8_t kMovImm32 = 0xb8;
constexpr uint8_t kAbsoluteModrm = 0x05;
constexpr uint8_t kNop = 0x90;
constexpr uint8_t kModMask = 0xc0;
constexpr uint8_t kModDisp32 = 0x80;
constexpr uint8_t kModRegister = 0xc0;
constexpr uint8_t kRmMask = 0x07;
constexpr uint8_t kRmSib = 0x04;
constexpr uint8_t kRegShift = 3;
constexpr uint8_t kRegMask = 0x38;
constexpr uint8_t kSibIndexNone = 0x20;
constexpr uint8_t kSibNoBase = 0x05;
constexpr uint8_t kSibBaseMask = 0x07;
constexpr uint8_t kIndexedField = 3;
constexpr uint8_t kAddExtension = 0;
constexpr uint8_t kStoreExtension = 0;
constexpr size_t kMovBytes = 5;
constexpr int32_t kSmallestImm8 = -128;
constexpr int32_t kLargestImm8 = 127;

uint32_t ReadDword(const uint8_t* at)
{
	uint32_t value = 0;
	memcpy(&value, at, sizeof(value));
	return value;
}

void WriteDword(uint8_t* at, uint32_t value)
{
	memcpy(at, &value, sizeof(value));
}

uint8_t Reg(uint8_t modrm)
{
	return static_cast<uint8_t>((modrm >> kRegShift) & kRmMask);
}

bool CarriesAddress(Kind kind)
{
	return kind == Kind::Address || kind == Kind::End;
}

bool Count(const Site& site, int count, uint8_t* out)
{
	const int32_t stock = site.width == 1
		? static_cast<int8_t>(site.stock[site.field])
		: static_cast<int32_t>(ReadDword(site.stock + site.field));

	const int32_t value = stock + count - CharaCeilingSites::kStockCount;

	if (site.width != 1)
	{
		WriteDword(out + site.field, static_cast<uint32_t>(value));
		return true;
	}

	if (value < kSmallestImm8 || value > kLargestImm8)
		return false;

	out[site.field] = static_cast<uint8_t>(value);
	return true;
}

bool Load(uint8_t* out, size_t length, uint8_t reg, uint32_t address)
{
	if (length < kMovBytes)
		return false;

	out[0] = static_cast<uint8_t>(kMovImm32 + reg);
	WriteDword(out + 1, address);
	memset(out + kMovBytes, kNop, length - kMovBytes);
	return true;
}

bool Member(const Site& site, uint32_t table, uint8_t* out)
{
	const Shape& shape = CharaCeilingSites::ShapeOf(site.table);
	const uint8_t opcode = site.stock[0];
	const uint8_t modrm = site.stock[1];
	const uint32_t address = table + (ReadDword(site.stock + site.field) - shape.memberOffset);
	const bool framed = (modrm & kModMask) == kModDisp32 && (modrm & kRmMask) != kRmSib;

	if (opcode == kLea && framed)
		return Load(out, site.length, Reg(modrm), address);

	if (opcode == kGroupImm32 && (modrm & kModMask) == kModRegister && Reg(modrm) == kAddExtension)
		return Load(out, site.length, static_cast<uint8_t>(modrm & kRmMask), address);

	if (opcode != kStoreImm8 || !framed || Reg(modrm) != kStoreExtension)
		return false;

	out[1] = kAbsoluteModrm;
	WriteDword(out + site.field, address);
	return true;
}

bool Indexed(const Site& site, uint32_t table, uint8_t* out)
{
	const Shape& shape = CharaCeilingSites::ShapeOf(site.table);
	const uint8_t modrm = site.stock[1];
	const uint8_t sib = site.stock[2];
	const bool scaled = (modrm & kModMask) == kModDisp32 && (modrm & kRmMask) == kRmSib &&
		(sib & kRegMask) != kSibIndexNone && (sib & kSibBaseMask) != kSibNoBase;

	if (site.field != kIndexedField || !scaled)
		return false;

	out[1] = static_cast<uint8_t>((modrm & kRegMask) | kRmSib);
	out[2] = static_cast<uint8_t>((sib & ~kSibBaseMask) | kSibNoBase);
	WriteDword(out + site.field, table + (ReadDword(site.stock + site.field) - shape.memberOffset));
	return true;
}

}

bool CharaCeilingPatch::Matches(const Site& site, const uint8_t* live, uint32_t imageBase)
{
	uint8_t expected[CharaCeilingSites::kLongestSite] = {};
	memcpy(expected, site.stock, site.length);

	if (CarriesAddress(site.kind))
	{
		const uint32_t stock = ReadDword(site.stock + site.field);
		WriteDword(expected + site.field, stock - CharaCeilingSites::kPreferredBase + imageBase);
	}

	return memcmp(expected, live, site.length) == 0;
}

bool CharaCeilingPatch::Build(const Site& site, const Bases& bases, int count, uint8_t* out)
{
	memcpy(out, site.stock, site.length);

	if (site.kind == Kind::Count)
		return Count(site, count, out);

	if (site.table == Table::None)
		return false;

	const Shape& shape = CharaCeilingSites::ShapeOf(site.table);
	const uint32_t table = bases.tables[static_cast<int>(site.table)];

	switch (site.kind)
	{
	case Kind::Address:
		WriteDword(out + site.field, table + (ReadDword(site.stock + site.field) - shape.stockVa));
		return true;

	case Kind::End:
		WriteDword(out + site.field, table + shape.head + static_cast<uint32_t>(count) * shape.stride);
		return true;

	case Kind::Member:
		return Member(site, table, out);

	case Kind::Indexed:
		return Indexed(site, table, out);

	default:
		return false;
	}
}

size_t CharaCeilingPatch::TableBytes(Table table, int count)
{
	const Shape& shape = CharaCeilingSites::ShapeOf(table);
	return shape.head + static_cast<size_t>(count) * shape.stride;
}
