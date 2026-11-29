#include "Training/Setups/SetupCodec.h"

#include "Core/Formats/Base64.h"
#include "Core/Formats/Deflate.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr char kFamily[] = "U2S";
constexpr char kVersion = '1';
constexpr size_t kFamilyLength = sizeof(kFamily) - 1;
constexpr size_t kChecksumDigits = 8;
constexpr uint32_t kMostBytes = 4u * 1024u * 1024u;

class Writer
{
public:
	void U8(uint8_t value) { m_bytes.push_back(value); }

	void U32(uint32_t value)
	{
		for (int shift = 0; shift < 32; shift += 8)
			m_bytes.push_back(static_cast<uint8_t>(value >> shift));
	}

	void Bytes(const void* data, size_t size)
	{
		U32(static_cast<uint32_t>(size));
		const uint8_t* const first = static_cast<const uint8_t*>(data);
		m_bytes.insert(m_bytes.end(), first, first + size);
	}

	const std::vector<uint8_t>& Result() const { return m_bytes; }

private:
	std::vector<uint8_t> m_bytes;
};

class Reader
{
public:
	explicit Reader(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}

	bool U8(uint8_t& out)
	{
		if (Left() < 1)
			return false;

		out = m_bytes[m_at++];
		return true;
	}

	bool U32(uint32_t& out)
	{
		if (Left() < 4)
			return false;

		out = 0;

		for (int index = 0; index < 4; ++index)
			out |= static_cast<uint32_t>(m_bytes[m_at++]) << (index * 8);

		return true;
	}

	bool Bytes(std::vector<uint8_t>& out)
	{
		uint32_t size = 0;

		if (!U32(size) || size > Left())
			return false;

		out.assign(m_bytes.begin() + m_at, m_bytes.begin() + m_at + size);
		m_at += size;
		return true;
	}

	bool Text(std::string& out)
	{
		std::vector<uint8_t> bytes;

		if (!Bytes(bytes))
			return false;

		out.assign(bytes.begin(), bytes.end());
		return true;
	}

	bool Finished() const { return Left() == 0; }

private:
	size_t Left() const { return m_bytes.size() - m_at; }

	const std::vector<uint8_t>& m_bytes;
	size_t m_at = 0;
};

std::vector<uint8_t> Pack(const TrainingSetup::Setup& setup)
{
	Writer writer;
	writer.U8(static_cast<uint8_t>(setup.scope));
	writer.U32(setup.blockVersion);
	writer.Bytes(setup.block.data(), setup.block.size());

	if (setup.scope == TrainingSetup::Scope::Pair)
	{
		writer.U32(static_cast<uint32_t>(setup.homeChara));
		writer.U32(static_cast<uint32_t>(setup.dummyChara));
		writer.U32(static_cast<uint32_t>(setup.pair.size()));

		for (uint32_t value : setup.pair)
			writer.U32(value);

		for (const std::string& recording : setup.recordings)
			writer.Bytes(recording.data(), recording.size());
	}

	if (!setup.extras.empty())
	{
		writer.U32(static_cast<uint32_t>(setup.extras.size()));

		for (uint32_t value : setup.extras)
			writer.U32(value);
	}

	return writer.Result();
}

bool UnpackExtras(Reader& reader, TrainingSetup::Setup& out)
{
	if (reader.Finished())
		return true;

	uint32_t count = 0;

	if (!reader.U32(count) || count > kMostBytes / 4)
		return false;

	out.extras.resize(count);

	for (uint32_t& value : out.extras)
	{
		if (!reader.U32(value))
			return false;
	}

	return true;
}

bool UnpackPair(Reader& reader, TrainingSetup::Setup& out)
{
	uint32_t home = 0;
	uint32_t dummy = 0;
	uint32_t count = 0;

	if (!reader.U32(home) || !reader.U32(dummy) || !reader.U32(count) || count > kMostBytes / 4)
		return false;

	out.homeChara = static_cast<int>(home);
	out.dummyChara = static_cast<int>(dummy);
	out.pair.resize(count);

	for (uint32_t& value : out.pair)
	{
		if (!reader.U32(value))
			return false;
	}

	for (std::string& recording : out.recordings)
	{
		if (!reader.Text(recording))
			return false;
	}

	return true;
}

bool Unpack(const std::vector<uint8_t>& bytes, TrainingSetup::Setup& out)
{
	Reader reader(bytes);
	uint8_t scope = 0;

	if (!reader.U8(scope) || scope > static_cast<uint8_t>(TrainingSetup::Scope::Pair))
		return false;

	out = TrainingSetup::Setup();
	out.scope = static_cast<TrainingSetup::Scope>(scope);

	if (!reader.U32(out.blockVersion) || !reader.Bytes(out.block))
		return false;

	if (out.scope == TrainingSetup::Scope::Pair && !UnpackPair(reader, out))
		return false;

	if (!UnpackExtras(reader, out))
		return false;

	return reader.Finished();
}

std::string WithoutSpaces(const std::string& text)
{
	std::string kept;
	kept.reserve(text.size());

	for (char c : text)
	{
		if (!isspace(static_cast<unsigned char>(c)))
			kept.push_back(c);
	}

	return kept;
}

bool IsOurFamily(const std::string& code)
{
	return code.size() > kFamilyLength + 1 && code.compare(0, kFamilyLength, kFamily) == 0 &&
		isdigit(static_cast<unsigned char>(code[kFamilyLength])) != 0 && code[kFamilyLength + 1] == '-';
}

bool ParseChecksum(const std::string& digits, uint32_t& out)
{
	if (digits.size() != kChecksumDigits)
		return false;

	char* end = nullptr;
	out = static_cast<uint32_t>(strtoul(digits.c_str(), &end, 16));
	return end == digits.c_str() + digits.size();
}

}

std::string SetupCodec::Encode(const TrainingSetup::Setup& setup)
{
	const std::vector<uint8_t> packed = Pack(setup);
	std::vector<uint8_t> compressed;

	if (!Deflate::Compress(packed.data(), packed.size(), compressed))
		return {};

	char checksum[kChecksumDigits + 1] = {};
	sprintf_s(checksum, "%08X", Deflate::Crc32(packed.data(), packed.size()));

	return std::string(kFamily) + kVersion + "-" + Base64::Encode(compressed) + "-" + checksum;
}

SetupCodec::Result SetupCodec::Decode(const std::string& code, TrainingSetup::Setup& out)
{
	const std::string text = WithoutSpaces(code);

	if (!IsOurFamily(text))
		return Result::NotACode;

	if (text[kFamilyLength] != kVersion)
		return Result::NewerFormat;

	const size_t bodyStart = kFamilyLength + 2;
	const size_t lastDash = text.rfind('-');

	if (lastDash == std::string::npos || lastDash < bodyStart)
		return Result::Damaged;

	uint32_t expected = 0;
	std::vector<uint8_t> compressed;
	std::vector<uint8_t> packed;

	if (!ParseChecksum(text.substr(lastDash + 1), expected) ||
		!Base64::Decode(text.substr(bodyStart, lastDash - bodyStart), compressed) ||
		!Deflate::Inflate(compressed.data(), compressed.size(), packed))
	{
		return Result::Damaged;
	}

	if (packed.size() > kMostBytes || Deflate::Crc32(packed.data(), packed.size()) != expected)
		return Result::Damaged;

	TrainingSetup::Setup decoded;

	if (!Unpack(packed, decoded))
		return Result::Damaged;

	out = decoded;
	return Result::Ok;
}
