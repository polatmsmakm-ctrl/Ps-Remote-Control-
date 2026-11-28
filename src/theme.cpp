#include "theme.h"

#include <imgui_internal.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
#include <sys/stat.h>

namespace theme
{

const ImVec4 BG        = ImVec4(0.039f, 0.047f, 0.071f, 1.0f);   // #0A0C12
const ImVec4 PANEL     = ImVec4(0.078f, 0.094f, 0.133f, 1.0f);   // #141822
const ImVec4 ACCENT    = ImVec4(0.878f, 0.208f, 0.247f, 1.0f);   // #E0353F
const ImVec4 ACCENT_HI = ImVec4(1.000f, 0.302f, 0.341f, 1.0f);   // #FF4D57
const ImVec4 TEXT      = ImVec4(0.910f, 0.918f, 0.941f, 1.0f);
const ImVec4 MUTED     = ImVec4(0.541f, 0.565f, 0.627f, 1.0f);
const ImVec4 OK        = ImVec4(0.239f, 0.863f, 0.518f, 1.0f);
const ImVec4 WARN      = ImVec4(0.961f, 0.722f, 0.239f, 1.0f);
const ImVec4 BAD       = ImVec4(1.000f, 0.353f, 0.373f, 1.0f);

Fonts fonts;
static float g_scale = 1.0f;

float scale() { return g_scale; }

static bool exists(const std::string &p)
{
	struct stat s;
	return stat(p.c_str(), &s) == 0;
}

static std::string first_font(const std::vector<std::string> &candidates)
{
	for(const std::string &c : candidates)
		if(exists(c))
			return c;
	return {};
}

void apply(float s)
{
	g_scale = s;
	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->Clear();

#ifdef _WIN32
	std::string windir = getenv("WINDIR") ? getenv("WINDIR") : "C:\\Windows";
	std::string regular = first_font({windir + "\\Fonts\\segoeui.ttf", windir + "\\Fonts\\arial.ttf"});
	std::string bold = first_font({windir + "\\Fonts\\segoeuib.ttf", windir + "\\Fonts\\arialbd.ttf"});
#else
	std::string regular = first_font({"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
		"/usr/share/fonts/TTF/DejaVuSans.ttf", "/System/Library/Fonts/Helvetica.ttc"});
	std::string bold = first_font({"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
		"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"});
#endif
	if(bold.empty())
		bold = regular;
	ImFontConfig cfg;
	cfg.OversampleH = 2;
	cfg.OversampleV = 2;
	if(!regular.empty())
	{
		fonts.body = io.Fonts->AddFontFromFileTTF(regular.c_str(), 18.0f * s, &cfg);
		fonts.small = io.Fonts->AddFontFromFileTTF(regular.c_str(), 15.0f * s, &cfg);
		fonts.title = io.Fonts->AddFontFromFileTTF(bold.c_str(), 26.0f * s, &cfg);
		fonts.huge = io.Fonts->AddFontFromFileTTF(bold.c_str(), 40.0f * s, &cfg);
	}
	if(!fonts.body)
	{
		ImFontConfig d;
		d.SizePixels = 15.0f * s;
		fonts.body = fonts.small = fonts.title = fonts.huge = io.Fonts->AddFontDefault(&d);
	}

	ImGuiStyle &st = ImGui::GetStyle();
	st = ImGuiStyle();
	st.WindowRounding = 0.0f;
	st.ChildRounding = 14.0f;
	st.FrameRounding = 10.0f;
	st.PopupRounding = 12.0f;
	st.GrabRounding = 10.0f;
	st.TabRounding = 8.0f;
	st.ScrollbarRounding = 10.0f;
	st.WindowBorderSize = 0.0f;
	st.ChildBorderSize = 0.0f;
	st.PopupBorderSize = 1.0f;
	st.FrameBorderSize = 0.0f;
	st.WindowPadding = ImVec2(28, 24);
	st.FramePadding = ImVec2(14, 10);
	st.ItemSpacing = ImVec2(12, 12);
	st.ItemInnerSpacing = ImVec2(10, 8);
	st.ScrollbarSize = 12.0f;
	st.GrabMinSize = 16.0f;

	ImVec4 *c = st.Colors;
	c[ImGuiCol_Text] = TEXT;
	c[ImGuiCol_TextDisabled] = MUTED;
	c[ImGuiCol_WindowBg] = BG;
	c[ImGuiCol_ChildBg] = PANEL;
	c[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.105f, 0.15f, 0.98f);
	c[ImGuiCol_Border] = ImVec4(1, 1, 1, 0.08f);
	c[ImGuiCol_FrameBg] = ImVec4(0.11f, 0.13f, 0.18f, 1.0f);
	c[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.16f, 0.22f, 1.0f);
	c[ImGuiCol_FrameBgActive] = ImVec4(0.17f, 0.19f, 0.26f, 1.0f);
	c[ImGuiCol_TitleBg] = BG;
	c[ImGuiCol_TitleBgActive] = BG;
	c[ImGuiCol_Button] = ImVec4(0.14f, 0.16f, 0.22f, 1.0f);
	c[ImGuiCol_ButtonHovered] = ImVec4(0.19f, 0.21f, 0.29f, 1.0f);
	c[ImGuiCol_ButtonActive] = ImVec4(0.23f, 0.25f, 0.34f, 1.0f);
	c[ImGuiCol_Header] = ImVec4(ACCENT.x, ACCENT.y, ACCENT.z, 0.25f);
	c[ImGuiCol_HeaderHovered] = ImVec4(ACCENT.x, ACCENT.y, ACCENT.z, 0.35f);
	c[ImGuiCol_HeaderActive] = ImVec4(ACCENT.x, ACCENT.y, ACCENT.z, 0.45f);
	c[ImGuiCol_CheckMark] = ACCENT_HI;
	c[ImGuiCol_SliderGrab] = ACCENT;
	c[ImGuiCol_SliderGrabActive] = ACCENT_HI;
	c[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.07f);
	c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
	c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.10f);
	c[ImGuiCol_NavCursor] = ACCENT_HI;
	c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f);
	c[ImGuiCol_TextSelectedBg] = ImVec4(ACCENT.x, ACCENT.y, ACCENT.z, 0.35f);
	st.ScaleAllSizes(s);
}

static ImU32 col(const ImVec4 &c, float a = 1.0f)
{
	return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * a));
}

void logo(ImDrawList *dl, ImVec2 c, float size, float glow)
{
	float r = size * 0.5f;
	// soft glow
	for(int i = 6; i >= 1; i--)
		dl->AddCircleFilled(c, r * (1.0f + i * 0.09f), col(ACCENT, 0.035f * glow), 64);
	// ring
	dl->AddCircleFilled(c, r, col(PANEL), 64);
	dl->AddCircle(c, r * 0.92f, col(ACCENT), 64, size * 0.06f);
	// play mark, a little right of centre so it looks balanced
	float t = r * 0.42f;
	ImVec2 a(c.x - t * 0.62f, c.y - t), b(c.x - t * 0.62f, c.y + t), p(c.x + t * 0.95f, c.y);
	dl->AddTriangleFilled(a, b, p, col(TEXT));
	// signal arcs, top right
	ImVec2 o(c.x + r * 0.62f, c.y - r * 0.62f);
	for(int i = 0; i < 3; i++)
	{
		float rr = r * (0.16f + 0.15f * i);
		dl->PathArcTo(o, rr, -IM_PI * 0.95f, -IM_PI * 0.55f, 12);
		dl->PathStroke(col(ACCENT_HI, 1.0f - 0.25f * i), 0, size * 0.045f);
	}
}

static bool button_impl(const char *label, ImVec2 size, bool filled, bool enabled, const ImVec4 *text = nullptr)
{
	ImGuiStyle &st = ImGui::GetStyle();
	if(filled)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, enabled ? ACCENT : ImVec4(0.25f, 0.26f, 0.3f, 1));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, enabled ? ACCENT_HI : ImVec4(0.25f, 0.26f, 0.3f, 1));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, enabled ? ImVec4(0.75f, 0.15f, 0.2f, 1) : ImVec4(0.25f, 0.26f, 0.3f, 1));
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, enabled ? 1.0f : 0.5f));
	}
	else
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.04f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.09f));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.14f));
		ImGui::PushStyleColor(ImGuiCol_Text, text ? *text : TEXT);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * g_scale);
	}
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.FramePadding.x * 1.3f, st.FramePadding.y * 1.1f));
	if(!enabled)
		ImGui::BeginDisabled();
	bool pressed = ImGui::Button(label, size);
	if(!enabled)
		ImGui::EndDisabled();
	ImGui::PopStyleVar(filled ? 1 : 2);
	ImGui::PopStyleColor(4);
	return pressed && enabled;
}

bool big_button(const char *label, ImVec2 size, bool enabled) { return button_impl(label, size, true, enabled); }
bool ghost_button(const char *label, ImVec2 size, const ImVec4 *text) { return button_impl(label, size, false, true, text); }

void text_muted(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	ImGui::PushStyleColor(ImGuiCol_Text, MUTED);
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextV(fmt, ap);
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	va_end(ap);
}

void text_colored_wrapped(const ImVec4 &c, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	ImGui::PushStyleColor(ImGuiCol_Text, c);
	ImGui::PushTextWrapPos(0.0f);
	ImGui::TextV(fmt, ap);
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	va_end(ap);
}

void chip(const char *label, const ImVec4 &color)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImGui::PushFont(fonts.small);
	ImVec2 ts = ImGui::CalcTextSize(label);
	ImVec2 p = ImGui::GetCursorScreenPos();
	float padx = 10 * g_scale, pady = 4 * g_scale, dot = 4 * g_scale;
	ImVec2 sz(ts.x + padx * 2 + dot * 3, ts.y + pady * 2);
	dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), col(color, 0.16f), sz.y * 0.5f);
	dl->AddCircleFilled(ImVec2(p.x + padx + dot, p.y + sz.y * 0.5f), dot, col(color));
	dl->AddText(ImVec2(p.x + padx + dot * 3, p.y + pady), col(color), label);
	ImGui::Dummy(sz);
	ImGui::PopFont();
}

void spinner(float radius, const ImVec4 &color)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImVec2 p = ImGui::GetCursorScreenPos();
	ImVec2 c(p.x + radius, p.y + radius);
	float t = (float)ImGui::GetTime() * 5.0f;
	dl->PathArcTo(c, radius * 0.8f, t, t + IM_PI * 1.4f, 24);
	dl->PathStroke(col(color), 0, radius * 0.22f);
	ImGui::Dummy(ImVec2(radius * 2, radius * 2));
}

} // namespace theme
