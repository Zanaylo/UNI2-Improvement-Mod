#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Batch2D
{
	struct PassEntries
	{
		std::string vertex;
		std::string pixel;
	};

	enum class SamplerFilter : unsigned char
	{
		Unset,
		Point,
		Linear,
	};

	enum class SamplerAddress : unsigned char
	{
		Unset,
		Clamp,
		Wrap,
		Mirror,
		Border,
	};

	struct SamplerSpec
	{
		std::string texture;
		SamplerFilter magnification = SamplerFilter::Unset;
		SamplerFilter minification = SamplerFilter::Unset;
		SamplerAddress addressU = SamplerAddress::Unset;
		SamplerAddress addressV = SamplerAddress::Unset;
	};

	struct Field
	{
		std::string type;
		std::string name;
		std::string semantic;
	};

	struct Signature
	{
		std::string returnType;
		std::vector<Field> parameters;
	};

	struct RegisterBinding
	{
		std::string name;
		uint32_t index;
	};

	std::string StripComments(std::string_view source);
	std::vector<RegisterBinding> FindConstantRegisters(std::string_view code);
	std::string StripConstantRegisters(std::string_view code);
	bool FindPass(std::string_view code, std::string_view technique, PassEntries& pass, uint32_t passIndex = 0);
	bool FindSampler(std::string_view code, std::string_view sampler, SamplerSpec& spec);
	bool FindStruct(std::string_view code, std::string_view name, std::vector<Field>& fields);
	bool FindSignature(std::string_view code, std::string_view function, Signature& signature);
	std::string FirstCompilerError(std::string_view messages);
}
