#include "Game/Engine/GameDraw.h"

#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"

namespace {

constexpr uint8_t kCallRel32 = 0xE8;
constexpr uintptr_t kCallBytes = 5;

typedef QueuedSprite::Command*(__fastcall* TakeSpriteFn)(void* queue);
typedef void(__fastcall* InitSpriteFn)(QueuedSprite::Command* command);

typedef void(__fastcall* TextFn)(void* font, void* unused, int zero, int x, int y, const char* text,
	uint32_t colour, int layer);

uintptr_t Function(uintptr_t rva)
{
	const uintptr_t address = CodeSignatures::Address(rva);

	return IsAddressInGameModule(address) ? address : 0;
}

// The function that takes a free command has a twin with the same first 100 bytes, so no signature finds it alone.
TakeSpriteFn TakeSprite()
{
	static uintptr_t s_resolvedFrom = 0;
	static uintptr_t s_target = 0;

	const uintptr_t fill = Function(GameOffsets::kFnQueueFill);

	if (fill == 0 || fill == s_resolvedFrom)
		return reinterpret_cast<TakeSpriteFn>(s_target);

	const uint8_t* const call = reinterpret_cast<const uint8_t*>(fill + GameOffsets::kQueueFillTakeCall);
	s_resolvedFrom = fill;

	if (*call != kCallRel32)
		return nullptr;

	const uintptr_t target = reinterpret_cast<uintptr_t>(call) + kCallBytes + *reinterpret_cast<const int32_t*>(call + 1);
	s_target = IsAddressInGameModule(target) ? target : 0;
	return reinterpret_cast<TakeSpriteFn>(s_target);
}

uint8_t* Font(int requested)
{
	uint32_t index = static_cast<uint32_t>(requested);
	uint32_t font = 0;

	if (requested == GameDraw::kCurrentFont &&
		!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFontIndex)), index))
		return nullptr;

	if (index >= GameOffsets::kFontCount)
		return nullptr;

	if (!TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kFontTable) + index * 4), font) ||
		font == 0)
		return nullptr;

	uint8_t loaded = 0;

	if (!TryReadMemory(&loaded, reinterpret_cast<const void*>(font + 4), sizeof(loaded)) || loaded == 0)
		return nullptr;

	return reinterpret_cast<uint8_t*>(font);
}

int& Field(uint8_t* font, uintptr_t offset)
{
	return *reinterpret_cast<int*>(font + offset);
}

uintptr_t TextFunction(GameDraw::Align align)
{
	switch (align)
	{
	case GameDraw::Align_Centre:
		return Function(GameOffsets::kFnTextCentre);
	case GameDraw::Align_Right:
		return Function(GameOffsets::kFnTextRight);
	default:
		return Function(GameOffsets::kFnTextLeft);
	}
}

void QueueFill(uintptr_t fill, int x, int y, int width, int height, uint32_t colour, int layer)
{
	__asm
	{
		push 1
		push layer
		push 0
		push colour
		push colour
		push colour
		push colour
		push height
		push width
		push y
		mov edx, x
		xor ecx, ecx
		call fill
		add esp, 0x28
	}
}

void QueuePush(uintptr_t target, uintptr_t queue, int layer, QueuedSprite::Command* command)
{
	__asm
	{
		push command
		mov edx, layer
		mov ecx, queue
		call target
		add esp, 4
	}
}

QueuedSprite::Scale OutputScale()
{
	if (*reinterpret_cast<const uint8_t*>(RvaToAddress(GameOffsets::kQueueScales)) == 0)
		return { 1.0f, 1.0f };

	return { *reinterpret_cast<const float*>(RvaToAddress(GameOffsets::kQueueScaleX)),
		*reinterpret_cast<const float*>(RvaToAddress(GameOffsets::kQueueScaleY)) };
}

}

bool GameDraw::IsReady()
{
	return Font(kCurrentFont) != nullptr && Function(GameOffsets::kFnQueueFill) != 0;
}

bool GameDraw::Fill(int x, int y, int width, int height, uint32_t colour, int layer)
{
	const uintptr_t fill = Function(GameOffsets::kFnQueueFill);

	if (fill == 0 || width <= 0 || height <= 0)
		return false;

	QueueFill(fill, x, y, width, height, colour, layer);
	return true;
}

bool GameDraw::Sprite(IDirect3DTexture9* texture, const QueuedSprite::Shape& shape, int layer)
{
	const TakeSpriteFn take = TakeSprite();
	const uintptr_t init = Function(GameOffsets::kFnQueueInitSprite);
	const uintptr_t push = Function(GameOffsets::kFnQueuePush);

	if (take == nullptr || init == 0 || push == 0)
		return false;

	void* const queue = reinterpret_cast<void*>(RvaToAddress(GameOffsets::kDrawQueue));
	QueuedSprite::Command* const command = take(queue);

	if (command == nullptr)
		return false;

	reinterpret_cast<InitSpriteFn>(init)(command);
	QueuedSprite::Write(*command, shape, reinterpret_cast<uint32_t>(texture), OutputScale());
	QueuePush(push, reinterpret_cast<uintptr_t>(queue), layer, command);
	return true;
}

bool GameDraw::Frame(int x, int y, int width, int height, uint32_t colour, int layer)
{
	return Fill(x, y, width, 1, colour, layer) && Fill(x, y + height - 1, width, 1, colour, layer) &&
		Fill(x, y, 1, height, colour, layer) && Fill(x + width - 1, y, 1, height, colour, layer);
}

bool GameDraw::Text(Align align, int x, int y, const char* text, uint32_t colour, int layer, Style style)
{
	uint8_t* const font = Font(style.font);
	const uintptr_t draw = TextFunction(align);

	if (font == nullptr || draw == 0 || text == nullptr)
		return false;

	const int scaleX = Field(font, GameOffsets::kFontScaleX);
	const int scaleY = Field(font, GameOffsets::kFontScaleY);

	Field(font, GameOffsets::kFontScaleX) = style.scale;
	Field(font, GameOffsets::kFontScaleY) = style.scale;

	reinterpret_cast<TextFn>(draw)(font, nullptr, 0, x, y, text, colour, layer);

	Field(font, GameOffsets::kFontScaleX) = scaleX;
	Field(font, GameOffsets::kFontScaleY) = scaleY;
	return true;
}

int GameDraw::LineHeight(Style style)
{
	uint8_t* const font = Font(style.font);

	if (font == nullptr)
		return 0;

	return Field(font, GameOffsets::kFontLineHeight) * style.scale / GameOffsets::kFontFullScale;
}
