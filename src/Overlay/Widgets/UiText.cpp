#include "Overlay/Widgets/UiText.h"

#include "Core/Text/Language.h"

#include <imgui.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

const ImVec4 kWarnColour = ImVec4(0.98f, 0.44f, 0.52f, 1.0f);
const ImVec4 kGoodColour = ImVec4(0.204f, 0.827f, 0.600f, 1.0f);
const char* const kLoneString = "%s";

void Wrapped(const ImVec4& colour, const char* format, va_list arguments)
{
	char text[1024] = {};

	if (strcmp(format, kLoneString) == 0)
		strncpy_s(text, Tr(va_arg(arguments, const char*)), _TRUNCATE);
	else
		vsnprintf(text, sizeof(text), Tr(format), arguments);

	ImGui::PushStyleColor(ImGuiCol_Text, colour);
	ImGui::TextWrapped("%s", text);
	ImGui::PopStyleColor();
}

}

ImVec4 UiText::GoodColour()
{
	return kGoodColour;
}

void UiText::Help(const char* text)
{
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");

	if (!ImGui::IsItemHovered())
		return;

	ImGui::BeginTooltip();
	ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
	ImGui::TextUnformatted(Tr(text));
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

void UiText::Muted(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	Wrapped(ImGui::GetStyle().Colors[ImGuiCol_TextDisabled], format, arguments);
	va_end(arguments);
}

void UiText::Warn(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	Wrapped(kWarnColour, format, arguments);
	va_end(arguments);
}

void UiText::Good(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	Wrapped(kGoodColour, format, arguments);
	va_end(arguments);
}
