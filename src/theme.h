// The look: colours, fonts, the drawn logo, and a few styled widgets.
#pragma once

#include <imgui.h>

namespace theme
{

// Palette
extern const ImVec4 BG;        // window background
extern const ImVec4 PANEL;     // cards
extern const ImVec4 ACCENT;    // buttons, highlights
extern const ImVec4 ACCENT_HI;
extern const ImVec4 TEXT;
extern const ImVec4 MUTED;
extern const ImVec4 OK;        // green: ready
extern const ImVec4 WARN;      // amber: rest mode
extern const ImVec4 BAD;       // red: errors

struct Fonts
{
	ImFont *body = nullptr;
	ImFont *small = nullptr;
	ImFont *title = nullptr;
	ImFont *huge = nullptr;
};
extern Fonts fonts;

// scale = display DPI / 96
void apply(float scale);
float scale();

// The logo: a play mark inside a ring with signal arcs, drawn, no image files.
void logo(ImDrawList *dl, ImVec2 center, float size, float glow = 1.0f);

// A wide, filled, rounded button in the accent colour.
bool big_button(const char *label, ImVec2 size = ImVec2(0, 0), bool enabled = true);
// A quieter outlined button.
bool ghost_button(const char *label, ImVec2 size = ImVec2(0, 0), const ImVec4 *text = nullptr);
// Text in a colour, wrapped.
void text_muted(const char *fmt, ...);
void text_colored_wrapped(const ImVec4 &c, const char *fmt, ...);
// A small rounded chip ("Ready", "Rest mode").
void chip(const char *label, const ImVec4 &color);
// A spinner for waiting states.
void spinner(float radius, const ImVec4 &color);

} // namespace theme
