#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include "core/types.h"
#include "gfx/drawlist.h"
#include "gfx/font.h"
#include "gfx/image.h"

namespace ui {

using core::Col;
using core::Rect;
using core::Vec2;

enum class AlignH { Left, Center, Right };
enum class AlignV { Top, Middle, Bottom };

struct Input {
    Vec2 mouse;
    bool down = false;
    bool pressed = false;
    bool released = false;
    float wheel = 0.f; // notches, up is positive
};

// The loader uses the same surface palette as the current Astral menu: the slate window and cards, the muted text
// roles, and the fixed lavender accent. Keep these values in step with menu_colors in src/ui/menu/internal.hpp.
struct Theme {
    // Opaque, unlike the menu: this window sits on the desktop, where other windows would show through the text.
    Col window = Col::hex(0x2F2F36);
    Col panel = Col(42.f / 255.f, 42.f / 255.f, 50.f / 255.f, 179.f / 255.f);
    Col popup = Col::hex(0x1A1A22);
    Col frame = Col::hex(0x3B3B42);
    Col frameHover = Col::hex(0x4A4A53);
    Col frameActive = Col::hex(0x565661);
    Col accent = Col::hex(0xB4B4D0);
    Col accentEnd = Col::hex(0xB4B4D0);
    Col text = Col::hex(0xF8F8F2);
    Col textDim = Col::hex(0xA1A1AA);
    Col border = Col(1.f, 1.f, 1.f, 15.f / 255.f);
    Col borderLight = Col(1.f, 1.f, 1.f, 30.f / 255.f);
    Col warn = Col::hex(0xE6B566);
    Col danger = Col(1.f, 0.45f, 0.48f);
    Col ink = Col::hex(0x121214); // readable dark label on the lavender accent buttons
    float radius = 6.f;
};

[[nodiscard]] inline Col mix_col(const Col& a, const Col& b, const float t) {
    return Col(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

struct Fonts {
    gfx::Font title;   // Inter Bold 17.5: product name and status headings
    gfx::Font header;  // Inter Bold 14: card section captions
    gfx::Font name;    // Inter Bold 12.5: footer identity
    gfx::Font body;    // Inter SemiBold 14: rows, buttons and the header page label
    gfx::Font detail;  // Inter SemiBold 12: details, hints and the footer
};

struct AnimState {
    float value = 0.f;
    bool initialized = false;
};

struct Context {
    gfx::DrawList draw;
    Input input;
    Theme theme;
    Fonts fonts;
    float dt = 0.f;
    float time = 0.f;
    float width = 0.f;
    float height = 0.f;
    uint32_t hot = 0;
    uint32_t active = 0;
    uint32_t hotNext = 0;
    std::vector<Rect> controls; // clickable areas of the last frame, so window dragging can leave them alone
    std::unordered_map<uint64_t, AnimState> anims;
};

struct FontData {
    const void* semiBold = nullptr;
    size_t semiBoldSize = 0;
    const void* bold = nullptr;
    size_t boldSize = 0;
};

Context& g();
bool init(ID3D11Device* dev, const FontData& fonts, float scale);
void shutdown();
void newFrame(const Input& in, float dt, float width, float height);
void endFrame();

inline gfx::DrawList& dl() { return g().draw; }
inline Theme& theme() { return g().theme; }
inline Fonts& fonts() { return g().fonts; }

uint32_t id(const char* str);

float anim(uint32_t widget, int slot, float target, float speed);
bool hovered(uint32_t widget, const Rect& r);
bool clicked(uint32_t widget, const Rect& r);
[[nodiscard]] bool over_control(const Vec2& p);

void text(gfx::Font& font, const Rect& box, const char* str, const Col& col, AlignH h = AlignH::Left,
          AlignV v = AlignV::Middle, float tracking = 0.f);

}
