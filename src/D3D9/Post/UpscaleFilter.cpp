#include "D3D9/Post/UpscaleFilter.h"

#include <d3d9.h>

#include "D3D9/Post/Shaders/BicubicShader.h"
#include "D3D9/Post/Shaders/BicubicShader5.h"
#include "D3D9/Post/Shaders/LanczosShader.h"
#include "D3D9/Post/Shaders/LanczosShader5.h"
#include "D3D9/Post/Shaders/SceneUpscaleShader.h"
#include "D3D9/Post/Shaders/SceneUpscaleShader5.h"

namespace {

struct Kernel
{
	const char* name;
	const char* description;
	const void* bytecode;
	UpscaleFilter::Bytecode bytecode12;
	bool linear;
};

const Kernel kKernels[UpscaleFilter::Kind_COUNT] = {
	{
		"Off",
		"UNI2's native bilinear stretch. No extra pass is drawn.",
		nullptr,
		{ nullptr, 0 },
		true,
	},
	{
		"Bicubic",
		"Catmull-Rom bicubic. Sharper than bilinear for about the same cost, and it never adds "
		"fake edges. The safe choice.",
		kBicubicShader,
		{ kBicubicShader5, sizeof(kBicubicShader5) },
		true,
	},
	{
		"Lanczos",
		"The sharpest option, but it can ring: a bright line next to a dark one gets a faint "
		"halo.",
		kLanczosShader,
		{ kLanczosShader5, sizeof(kLanczosShader5) },
		false,
	},
	{
		"FSR (EASU)",
		"AMD FSR upscaling. It follows the direction of each edge, so diagonals come out as clean "
		"lines instead of steps. The best of these for hand drawn art.",
		kSceneUpscaleShader,
		{ kSceneUpscaleShader5, sizeof(kSceneUpscaleShader5) },
		false,
	},
};

}

int UpscaleFilter::Clamp(int kind)
{
	if (kind < Kind_Off)
		return Kind_Off;

	if (kind >= Kind_COUNT)
		return Kind_COUNT - 1;

	return kind;
}

const char* UpscaleFilter::GetName(int kind)
{
	return kKernels[Clamp(kind)].name;
}

const char* UpscaleFilter::Describe(int kind)
{
	return kKernels[Clamp(kind)].description;
}

const void* UpscaleFilter::GetBytecode(int kind)
{
	return kKernels[Clamp(kind)].bytecode;
}

UpscaleFilter::Bytecode UpscaleFilter::GetBytecode12(int kind)
{
	return kKernels[Clamp(kind)].bytecode12;
}

bool UpscaleFilter::WantsLinear(int kind)
{
	return kKernels[Clamp(kind)].linear;
}
