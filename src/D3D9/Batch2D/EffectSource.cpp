#include "D3D9/Batch2D/EffectSource.h"

#include <cctype>
#include <cstring>
#include <regex>

namespace Batch2D {

namespace {

using Tokens = std::vector<std::string_view>;

constexpr size_t kMissing = static_cast<size_t>(-1);

bool IsWordStart(char c)
{
	return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool IsWordPart(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.';
}

Tokens Tokenize(std::string_view code)
{
	Tokens tokens;
	size_t at = 0;
	while (at < code.size())
	{
		const char c = code[at];
		if (std::isspace(static_cast<unsigned char>(c)) != 0)
		{
			++at;
			continue;
		}

		size_t end = at + 1;
		if (IsWordStart(c) || std::isdigit(static_cast<unsigned char>(c)) != 0)
		{
			while (end < code.size() && IsWordPart(code[end]))
				++end;
		}

		tokens.push_back(code.substr(at, end - at));
		at = end;
	}

	return tokens;
}

bool SameText(std::string_view left, const char* right)
{
	return left.size() == strlen(right) && _strnicmp(left.data(), right, left.size()) == 0;
}

bool Is(const Tokens& tokens, size_t at, std::string_view text)
{
	return at < tokens.size() && tokens[at] == text;
}

size_t Find(const Tokens& tokens, size_t from, size_t to, std::string_view text)
{
	for (size_t at = from; at < to && at < tokens.size(); ++at)
	{
		if (tokens[at] == text)
			return at;
	}

	return kMissing;
}

size_t Closing(const Tokens& tokens, size_t open)
{
	const std::string_view opener = tokens[open];
	const std::string_view closer = opener == "{" ? "}" : ")";
	int depth = 0;
	for (size_t at = open; at < tokens.size(); ++at)
	{
		depth += tokens[at] == opener ? 1 : 0;
		depth -= tokens[at] == closer ? 1 : 0;
		if (depth == 0)
			return at;
	}

	return kMissing;
}

std::string Joined(const Tokens& tokens, size_t from, size_t to)
{
	std::string text;
	for (size_t at = from; at < to; ++at)
	{
		if (!text.empty())
			text += ' ';

		text += tokens[at];
	}

	return text;
}

bool ReadField(const Tokens& tokens, size_t from, size_t to, Field& field)
{
	while (from < to && (tokens[from] == "in" || tokens[from] == "uniform"))
		++from;

	const size_t colon = Find(tokens, from, to, ":");
	const size_t nameAt = (colon == kMissing ? to : colon) - 1;
	if (to <= from || nameAt <= from || nameAt >= to)
		return false;

	field.type = Joined(tokens, from, nameAt);
	field.name = std::string(tokens[nameAt]);
	field.semantic = colon != kMissing && colon + 1 < to ? std::string(tokens[colon + 1]) : std::string();
	return true;
}

std::string EntryAfter(const Tokens& tokens, size_t from, size_t to, const char* state)
{
	for (size_t at = from; at + 4 < to; ++at)
	{
		if (SameText(tokens[at], state) && tokens[at + 1] == "=" && SameText(tokens[at + 2], "compile"))
			return std::string(tokens[at + 4]);
	}

	return std::string();
}

SamplerFilter FilterOf(std::string_view value)
{
	if (SameText(value, "point"))
		return SamplerFilter::Point;

	if (SameText(value, "linear") || SameText(value, "anisotropic"))
		return SamplerFilter::Linear;

	return SamplerFilter::Unset;
}

SamplerAddress AddressOf(std::string_view value)
{
	if (SameText(value, "clamp"))
		return SamplerAddress::Clamp;

	if (SameText(value, "wrap"))
		return SamplerAddress::Wrap;

	if (SameText(value, "mirror") || SameText(value, "mirroronce"))
		return SamplerAddress::Mirror;

	return SameText(value, "border") ? SamplerAddress::Border : SamplerAddress::Unset;
}

std::string_view ValueOf(const Tokens& tokens, size_t from, size_t to)
{
	for (size_t at = from; at < to; ++at)
	{
		if (IsWordStart(tokens[at][0]))
			return tokens[at];
	}

	return std::string_view();
}

void ReadSamplerState(const Tokens& tokens, size_t from, size_t to, SamplerSpec& spec)
{
	if (to < from + 3 || tokens[from + 1] != "=")
		return;

	const std::string_view state = tokens[from];
	const std::string_view value = ValueOf(tokens, from + 2, to);
	if (SameText(state, "texture"))
		spec.texture = std::string(value);
	else if (SameText(state, "magfilter"))
		spec.magnification = FilterOf(value);
	else if (SameText(state, "minfilter"))
		spec.minification = FilterOf(value);
	else if (SameText(state, "addressu"))
		spec.addressU = AddressOf(value);
	else if (SameText(state, "addressv"))
		spec.addressV = AddressOf(value);
}

}

std::string StripComments(std::string_view source)
{
	std::string code;
	code.reserve(source.size());
	size_t at = 0;
	while (at < source.size())
	{
		if (source.compare(at, 2, "//") == 0)
		{
			const size_t end = source.find('\n', at);
			at = end == std::string_view::npos ? source.size() : end;
			continue;
		}

		if (source.compare(at, 2, "/*") == 0)
		{
			const size_t end = source.find("*/", at + 2);
			at = end == std::string_view::npos ? source.size() : end + 2;
			code += ' ';
			continue;
		}

		code += source[at++];
	}

	return code;
}

bool FindPass(std::string_view code, std::string_view technique, PassEntries& pass, uint32_t passIndex)
{
	const Tokens tokens = Tokenize(code);
	for (size_t at = 0; at + 1 < tokens.size(); ++at)
	{
		if (tokens[at] != "technique" || tokens[at + 1] != technique)
			continue;

		const size_t open = Find(tokens, at + 2, tokens.size(), "{");
		const size_t close = open == kMissing ? kMissing : Closing(tokens, open);
		if (close == kMissing)
			return false;

		size_t cursor = open + 1;
		uint32_t seen = 0;
		while (cursor < close)
		{
			const size_t passAt = Find(tokens, cursor, close, "pass");
			if (passAt == kMissing)
				return false;

			const size_t passOpen = Find(tokens, passAt, close, "{");
			const size_t passClose = passOpen == kMissing ? kMissing : Closing(tokens, passOpen);
			if (passClose == kMissing)
				return false;

			if (seen == passIndex)
			{
				pass.vertex = EntryAfter(tokens, passOpen, passClose, "vertexshader");
				pass.pixel = EntryAfter(tokens, passOpen, passClose, "pixelshader");
				return true;
			}

			++seen;
			cursor = passClose + 1;
		}

		return false;
	}

	return false;
}

bool FindSampler(std::string_view code, std::string_view sampler, SamplerSpec& spec)
{
	const Tokens tokens = Tokenize(code);
	for (size_t at = 0; at + 3 < tokens.size(); ++at)
	{
		if (tokens[at] != sampler || tokens[at + 1] != "=" || !SameText(tokens[at + 2], "sampler_state") || tokens[at + 3] != "{")
			continue;

		const size_t close = Closing(tokens, at + 3);
		if (close == kMissing)
			return false;

		spec = SamplerSpec();
		for (size_t statement = at + 4; statement < close;)
		{
			const size_t end = Find(tokens, statement, close, ";");
			const size_t stop = end == kMissing ? close : end;
			ReadSamplerState(tokens, statement, stop, spec);
			statement = stop + 1;
		}

		return true;
	}

	return false;
}

bool FindStruct(std::string_view code, std::string_view name, std::vector<Field>& fields)
{
	const Tokens tokens = Tokenize(code);
	for (size_t at = 0; at + 2 < tokens.size(); ++at)
	{
		if (tokens[at] != "struct" || tokens[at + 1] != name || tokens[at + 2] != "{")
			continue;

		const size_t close = Closing(tokens, at + 2);
		if (close == kMissing)
			return false;

		fields.clear();
		for (size_t statement = at + 3; statement < close;)
		{
			const size_t end = Find(tokens, statement, close, ";");
			const size_t stop = end == kMissing ? close : end;
			Field field;
			if (ReadField(tokens, statement, stop, field))
				fields.push_back(field);

			statement = stop + 1;
		}

		return true;
	}

	return false;
}

std::vector<RegisterBinding> FindConstantRegisters(std::string_view code)
{
	static const std::regex binding(R"(([A-Za-z_]\w*)\s*(\[[^\]]*\])?\s*:\s*register\s*\(\s*[cC](\d+)\s*\))");
	const std::string text(code);
	std::vector<RegisterBinding> registers;
	for (std::sregex_iterator match(text.begin(), text.end(), binding), end; match != end; ++match)
		registers.push_back({ (*match)[1].str(), static_cast<uint32_t>(std::stoul((*match)[3].str())) });

	return registers;
}

std::string StripConstantRegisters(std::string_view code)
{
	static const std::regex annotation(R"(\s*:\s*register\s*\(\s*[cC]\d+\s*\))");
	return std::regex_replace(std::string(code), annotation, "");
}

std::string FirstCompilerError(std::string_view messages)
{
	const size_t error = messages.find(": error ");
	if (error == std::string_view::npos)
		return std::string(messages);

	const size_t lineStart = messages.rfind('\n', error);
	const size_t start = lineStart == std::string_view::npos ? 0 : lineStart + 1;
	const size_t end = messages.find('\n', error);
	return std::string(messages.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

bool FindSignature(std::string_view code, std::string_view function, Signature& signature)
{
	const Tokens tokens = Tokenize(code);
	for (size_t at = 1; at + 1 < tokens.size(); ++at)
	{
		if (tokens[at] != function || tokens[at + 1] != "(")
			continue;

		const size_t close = Closing(tokens, at + 1);
		const bool defined = close != kMissing &&
			(Is(tokens, close + 1, "{") || (Is(tokens, close + 1, ":") && Is(tokens, close + 3, "{")));
		if (!defined)
			continue;

		signature.returnType = std::string(tokens[at - 1]);
		signature.parameters.clear();
		for (size_t parameter = at + 2; parameter < close;)
		{
			const size_t comma = Find(tokens, parameter, close, ",");
			const size_t stop = comma == kMissing ? close : comma;
			Field field;
			if (ReadField(tokens, parameter, stop, field))
				signature.parameters.push_back(field);

			parameter = stop + 1;
		}

		return true;
	}

	return false;
}

}
