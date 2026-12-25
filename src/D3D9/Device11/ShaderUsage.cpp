#include "D3D9/Device11/ShaderUsage.h"

#include <cstring>

namespace Device11 {

namespace {

constexpr uint32_t FourCc(char a, char b, char c, char d)
{
	return static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 8 | static_cast<uint32_t>(c) << 16 |
		static_cast<uint32_t>(d) << 24;
}

constexpr uint32_t kContainer = FourCc('D', 'X', 'B', 'C');
constexpr uint32_t kShaderCode = FourCc('S', 'H', 'D', 'R');
constexpr uint32_t kShaderCode5 = FourCc('S', 'H', 'E', 'X');
constexpr size_t kChunkCountAt = 28;
constexpr size_t kChunkOffsetsAt = 32;
constexpr size_t kChunkHeader = 8;
constexpr size_t kWord = sizeof(uint32_t);
constexpr size_t kProgramHeaderWords = 2;
constexpr uint32_t kShaderModel51 = 0x51;
constexpr uint32_t kVersionMask = 0xFF;
constexpr uint32_t kOpcodeMask = 0x7FF;
constexpr uint32_t kLengthShift = 24;
constexpr uint32_t kLengthMask = 0x7F;
constexpr uint32_t kExtended = 0x80000000u;
constexpr uint32_t kCustomData = 53;
constexpr uint32_t kDeclareResource = 88;
constexpr uint32_t kDeclareConstants = 89;
constexpr uint32_t kDeclareSampler = 90;
constexpr uint32_t kRegisterBytes = 16;

class Words
{
public:
	Words(const void* data, size_t bytes) : m_data(static_cast<const uint8_t*>(data)), m_count(bytes / kWord) {}

	bool Read(size_t index, uint32_t& value) const
	{
		if (index >= m_count)
			return false;

		memcpy(&value, m_data + index * kWord, kWord);
		return true;
	}

	size_t Count() const { return m_count; }

private:
	const uint8_t* m_data;
	size_t m_count;
};

bool FindCode(const uint8_t* bytes, size_t size, const uint8_t*& code, size_t& codeBytes)
{
	const Words words(bytes, size);
	uint32_t magic = 0;
	uint32_t chunks = 0;
	if (!words.Read(0, magic) || magic != kContainer || !words.Read(kChunkCountAt / kWord, chunks))
		return false;

	for (uint32_t chunk = 0; chunk < chunks; ++chunk)
	{
		uint32_t offset = 0;
		if (!words.Read(kChunkOffsetsAt / kWord + chunk, offset) || offset > size || size - offset < kChunkHeader)
			return false;

		uint32_t header[2] = {};
		memcpy(header, bytes + offset, sizeof(header));
		if (header[0] != kShaderCode && header[0] != kShaderCode5)
			continue;

		if (header[1] > size - offset - kChunkHeader)
			return false;

		code = bytes + offset + kChunkHeader;
		codeBytes = header[1];
		return true;
	}

	return false;
}

void Declare(const Words& words, size_t at, uint32_t opcode, ShaderUsage& usage)
{
	uint32_t operand = 0;
	size_t next = at + 1;
	if (!words.Read(next++, operand))
		return;

	while ((operand & kExtended) != 0 && words.Read(next, operand))
		++next;

	uint32_t slot = 0;
	if (!words.Read(next++, slot))
		return;

	if (opcode == kDeclareResource && slot < kTextureSlots)
		usage.textures |= 1u << slot;

	if (opcode == kDeclareSampler && slot < kSamplerSlots)
		usage.samplers |= 1u << slot;

	uint32_t registers = 0;
	if (opcode == kDeclareConstants && slot < kConstantSlots && words.Read(next, registers))
		usage.constantBytes[slot] = registers * kRegisterBytes;
}

}

bool ReadShaderUsage(const void* code, size_t size, ShaderUsage& usage)
{
	usage = {};
	const uint8_t* program = nullptr;
	size_t programBytes = 0;
	if (code == nullptr || !FindCode(static_cast<const uint8_t*>(code), size, program, programBytes))
		return false;

	const Words words(program, programBytes);
	uint32_t version = 0;
	if (!words.Read(0, version) || (version & kVersionMask) >= kShaderModel51)
		return false;

	for (size_t at = kProgramHeaderWords; at < words.Count();)
	{
		uint32_t token = 0;
		words.Read(at, token);
		const uint32_t opcode = token & kOpcodeMask;
		uint32_t length = token >> kLengthShift & kLengthMask;
		if (opcode == kCustomData && !words.Read(at + 1, length))
			return false;

		if (length == 0)
			return false;

		if (opcode == kDeclareResource || opcode == kDeclareConstants || opcode == kDeclareSampler)
			Declare(words, at, opcode, usage);

		at += length;
	}

	return true;
}

}
