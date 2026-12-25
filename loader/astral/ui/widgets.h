#pragma once
#include "ui/ui.h"

namespace ui {

// Header chrome matching the Astral menu: the accent gradient, the drifting star field, and the white product name.
void titleBar(const Rect& panel, float barHeight, const char* title, const char* section, float time);
bool closeButton(const char* name, const Rect& r);

// A menu-style card surface. The header already names the screen, so it carries no caption of its own.
void card(const Rect& r);

// Buttons mirror the menu's accent pill and secondary frame buttons. Primary buttons use the readable dark ink.
// Text that can be clicked. The clickable area is `r`; the text is centred in its height.
bool textLink(const char* name, const Rect& r, const char* label, AlignH align);
bool button(const char* name, const Rect& r, const char* label, bool primary, bool enabled = true);

// The round status badge shared by the update, success and failure screens, so one shape carries through them.
void ringBase(const Vec2& center, float radius, const Col& tint);
void spinner(const Vec2& center, float radius, float thickness, float time);
void checkGlyph(const Vec2& center, float radius, float thickness, float progress, const Col& col);
void checkMark(const Vec2& center, float radius, float progress);
void alertGlyph(const Vec2& center, float radius, float thickness, const Col& col);

}
