#include "D3D9/Batch2D/EffectLink.h"

#include "D3D9/Batch2D/ScreenToClip.h"

#include <cctype>
#include <vector>

namespace Batch2D {

namespace {

constexpr const char* kLinkHeader = R"(
cbuffer LinkDraw : register(b1)
{
	float4 linkScreenOffset;
	float4 linkScreenScale;
	float2 linkViewportScale;
	float linkAlphaReference;
	uint linkFlags;
};
)";

constexpr const char* kPretransformedInput = R"(
struct LinkVertexIn
{
	float4 position : POSITION;
	float4 diffuse : COLOR0;
	float4 specular : COLOR1;
	float4 uv : TEXCOORD0;
};
)";

struct Inputs
{
	std::vector<Field> fields;
	bool asStruct;
	std::string structType;
};

std::string Normalized(const std::string& semantic)
{
	std::string text;
	for (const char c : semantic)
		text += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

	if (text.rfind("SV_", 0) == 0)
		text.erase(0, 3);

	if (!text.empty() && std::isdigit(static_cast<unsigned char>(text.back())) == 0)
		text += '0';

	return text;
}

bool IsPosition(const Field& field)
{
	const std::string semantic = Normalized(field.semantic);
	return semantic == "POSITION0" || semantic == "POSITIONT0" || semantic == "VPOS0";
}

bool IsPixelPosition(const Field& field)
{
	return Normalized(field.semantic) == "VPOS0";
}

// D3D9On12 interpolates every COLOR input at the centroid (psconv.cpp).
bool IsColour(const Field& field)
{
	return Normalized(field.semantic).rfind("COLOR", 0) == 0;
}

std::vector<Field> Carried(const std::vector<Field>& fields)
{
	std::vector<Field> carried;
	for (const Field& field : fields)
	{
		if (!IsPosition(field))
			carried.push_back(field);
	}

	return carried;
}

// ps_2_0 and ps_3_0 refuse to read a POSITION input, so the game's pixel shaders only declare it.
std::string FromLink(const Field& field)
{
	return IsPosition(field) ? "input.linkPosition" : "input." + field.name;
}

const char* ReadInputs(std::string_view code, const Signature& signature, Inputs& inputs)
{
	inputs.asStruct = signature.parameters.size() == 1 && signature.parameters[0].semantic.empty();
	if (!inputs.asStruct)
	{
		inputs.fields = signature.parameters;
		return nullptr;
	}

	inputs.structType = signature.parameters[0].type;
	return FindStruct(code, inputs.structType, inputs.fields) ? nullptr : "the pixel shader's input struct is not in the source";
}

const Field* WithSemantic(const std::vector<Field>& fields, const std::string& semantic)
{
	const std::string wanted = Normalized(semantic);
	for (const Field& field : fields)
	{
		if (Normalized(field.semantic) == wanted)
			return &field;
	}

	return nullptr;
}

std::string LinkStruct(const Inputs& pixel)
{
	std::string text = "\nstruct LinkPixelIn\n{\n\tfloat4 linkPosition : SV_Position;\n";
	for (const Field& field : Carried(pixel.fields))
		text += std::string("\t") + (IsColour(field) ? "centroid " : "") + field.type + " " + field.name + " : " + field.semantic + ";\n";

	return text + "};\n";
}

std::string PretransformedVertex(const Inputs& pixel)
{
	std::string text = kPretransformedInput;
	text += "\nLinkPixelIn LinkVertex(LinkVertexIn input)\n{\n\tLinkPixelIn output = (LinkPixelIn)0;\n";
	text += "\toutput.linkPosition = LinkScreenToClip(input.position, linkScreenOffset, linkScreenScale, linkViewportScale, (linkFlags & 2) != 0);\n";

	const std::pair<const char*, const char*> sources[] = { { "COLOR0", "diffuse" }, { "COLOR1", "specular" },
		{ "TEXCOORD0", "uv" } };
	for (const Field& field : Carried(pixel.fields))
	{
		for (const auto& source : sources)
		{
			if (Normalized(field.semantic) == source.first)
				text += "\toutput." + field.name + " = (" + field.type + ")input." + source.second + ";\n";
		}
	}

	return text + "\treturn output;\n}\n";
}

std::string Joined(const std::vector<Field>& fields, bool declare)
{
	std::string text;
	for (const Field& field : fields)
	{
		if (!text.empty())
			text += ", ";

		text += declare ? field.type + " " + field.name + (field.semantic.empty() ? "" : " : " + field.semantic) : field.name;
	}

	return text;
}

const char* GameVertex(std::string_view code, const std::string& entry, const Inputs& pixel, std::string& text)
{
	Signature signature;
	if (!FindSignature(code, entry, signature))
		return "the vertex shader is not in the source";

	std::vector<Field> outputs;
	if (!FindStruct(code, signature.returnType, outputs))
		return "the vertex shader does not return a struct from the source";

	const Field* position = nullptr;
	for (const Field& output : outputs)
		position = position == nullptr && IsPosition(output) ? &output : position;

	if (position == nullptr)
		return "the vertex shader writes no position";

	text = "\nLinkPixelIn LinkVertex(" + Joined(signature.parameters, true) + ")\n{\n";
	text += "\t" + signature.returnType + " game = " + entry + "(" + Joined(signature.parameters, false) + ");\n";
	text += "\tLinkPixelIn output = (LinkPixelIn)0;\n\toutput.linkPosition = game." + position->name + ";\n";
	// D3D9On12 adds the half pixel in clip space (vsconv.cpp); a viewport shifted by 0.5 left 1-LSB differences in
	// linear-filtered world sprites.
	text += "\toutput.linkPosition.xy = mad(linkViewportScale, output.linkPosition.w, output.linkPosition.xy);\n";
	for (const Field& field : Carried(pixel.fields))
	{
		const Field* source = WithSemantic(outputs, field.semantic);
		if (source != nullptr)
			text += "\toutput." + field.name + " = (" + field.type + ")game." + source->name + ";\n";
	}

	text += "\treturn output;\n}\n";
	return nullptr;
}

bool ColourSlot(const Field& field, uint32_t& slot)
{
	if (field.semantic == "COLOR" || field.semantic == "COLOR0")
	{
		slot = 0;
		return true;
	}

	if (field.semantic.size() == 6 && field.semantic.compare(0, 5, "COLOR") == 0 &&
		field.semantic[5] >= '1' && field.semantic[5] <= '3')
	{
		slot = static_cast<uint32_t>(field.semantic[5] - '0');
		return true;
	}

	return false;
}

std::string CallPixel(const std::string& entry, const Inputs& pixel, const std::string& resultType)
{
	std::string text;
	if (pixel.asStruct)
	{
		text += "\t" + pixel.structType + " game = (" + pixel.structType + ")0;\n";
		for (const Field& field : pixel.fields)
			text += "\tgame." + field.name + " = " + FromLink(field) + ";\n";

		text += "\t" + resultType + " colour = " + entry + "(game);\n";
		return text;
	}

	std::string arguments;
	for (const Field& field : pixel.fields)
		arguments += (arguments.empty() ? "" : ", ") + FromLink(field);

	text += "\t" + resultType + " colour = " + entry + "(" + arguments + ");\n";
	return text;
}

std::string Pixel(const std::string& entry, const Inputs& pixel)
{
	std::string text = "\nfloat4 LinkPixel(LinkPixelIn input) : SV_Target\n{\n";
	text += CallPixel(entry, pixel, "float4");
	text += "\tif ((linkFlags & 1) != 0 && !(saturate(colour.a) > linkAlphaReference))\n\t\tdiscard;\n";
	return text + "\treturn colour;\n}\n";
}

std::string PixelStruct(const std::string& entry, const std::string& returnType, const std::vector<Field>& outputs,
	const Inputs& pixel)
{
	std::string text = "\nstruct LinkPixelOut\n{\n";
	const Field* alphaSource = nullptr;
	for (const Field& field : outputs)
	{
		uint32_t slot = 0;
		ColourSlot(field, slot);
		if (slot == 0 && alphaSource == nullptr)
			alphaSource = &field;

		text += "\t" + field.type + " target" + std::to_string(slot) + " : SV_Target" + std::to_string(slot) + ";\n";
	}

	text += "};\n\nLinkPixelOut LinkPixel(LinkPixelIn input)\n{\n";
	text += CallPixel(entry, pixel, returnType);
	if (alphaSource != nullptr)
		text += "\tif ((linkFlags & 1) != 0 && !(saturate(colour." + alphaSource->name + ".a) > linkAlphaReference))\n\t\tdiscard;\n";

	text += "\tLinkPixelOut output = (LinkPixelOut)0;\n";
	for (const Field& field : outputs)
	{
		uint32_t slot = 0;
		ColourSlot(field, slot);
		text += "\toutput.target" + std::to_string(slot) + " = colour." + field.name + ";\n";
	}

	return text + "\treturn output;\n}\n";
}

}

const char* BuildLink(std::string_view code, const PassEntries& pass, bool pretransformed, std::string& hlsl)
{
	if (!pretransformed && pass.vertex.empty())
		return "world vertices without a vertex shader need the fixed-function transform";

	Signature pixelSignature;
	if (!FindSignature(code, pass.pixel, pixelSignature))
		return "the pixel shader is not in the source";

	std::vector<Field> pixelOutputs;
	const bool structOutput = pixelSignature.returnType != "float4";
	if (structOutput)
	{
		if (!FindStruct(code, pixelSignature.returnType, pixelOutputs) || pixelOutputs.empty())
			return "the pixel shader does not return float4 or a colour struct";

		for (const Field& field : pixelOutputs)
		{
			uint32_t slot = 0;
			if (!ColourSlot(field, slot))
				return "the pixel shader returns a non-colour field";
		}
	}

	Inputs pixel = {};
	const char* refusal = ReadInputs(code, pixelSignature, pixel);
	if (refusal != nullptr)
		return refusal;

	for (const Field& field : pixel.fields)
	{
		if (IsPixelPosition(field))
			return "the pixel shader reads the pixel position";
	}

	std::string vertex;
	if (pretransformed)
		vertex = PretransformedVertex(pixel);
	else
		refusal = GameVertex(code, pass.vertex, pixel, vertex);

	if (refusal != nullptr)
		return refusal;

	const std::string pixelText = structOutput ? PixelStruct(pass.pixel, pixelSignature.returnType, pixelOutputs, pixel)
		: Pixel(pass.pixel, pixel);
	hlsl = std::string(kLinkHeader) + kScreenToClipHlsl + LinkStruct(pixel) + vertex + pixelText;
	return nullptr;
}

}
