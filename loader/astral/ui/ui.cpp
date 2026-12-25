#include "ui/ui.h"

#include <algorithm>

namespace ui {

static Context g_ctx;

Context& g() { return g_ctx; }

bool init(ID3D11Device* dev, const FontData& data, const float scale) {
    Fonts& f = g_ctx.fonts;
    bool ok = true;

    // Same faces and cap-height-led sizing as the menu: Inter Bold for titles and card captions, Inter SemiBold
    // for rows. The loader is a small window, so every size is chosen to keep the same visual weight at 96 DPI.
    if (data.bold && data.boldSize) {
        ok &= f.title.createFromMemory(dev, data.bold, data.boldSize, 17.5f, scale);
        ok &= f.header.createFromMemory(dev, data.bold, data.boldSize, 14.f, scale);
        ok &= f.name.createFromMemory(dev, data.bold, data.boldSize, 12.5f, scale);
    } else {
        ok &= f.title.create(dev, L"Segoe UI Variable Display", 17.5f, 700, scale);
        ok &= f.header.create(dev, L"Segoe UI Variable Display", 14.f, 700, scale);
        ok &= f.name.create(dev, L"Segoe UI Variable Display", 12.5f, 700, scale);
    }

    if (data.semiBold && data.semiBoldSize) {
        ok &= f.body.createFromMemory(dev, data.semiBold, data.semiBoldSize, 14.f, scale);
        ok &= f.detail.createFromMemory(dev, data.semiBold, data.semiBoldSize, 12.f, scale);
    } else {
        ok &= f.body.create(dev, L"Segoe UI Variable Text", 14.f, 600, scale);
        ok &= f.detail.create(dev, L"Segoe UI Variable Text", 12.f, 600, scale);
    }
    return ok;
}

void shutdown() {
    g_ctx.fonts.title.destroy();
    g_ctx.fonts.header.destroy();
    g_ctx.fonts.name.destroy();
    g_ctx.fonts.body.destroy();
    g_ctx.fonts.detail.destroy();
    g_ctx.anims.clear();
}

void newFrame(const Input& in, float dt, float width, float height) {
    g_ctx.input = in;
    g_ctx.dt = dt;
    g_ctx.time += dt;
    g_ctx.width = width;
    g_ctx.height = height;
    g_ctx.hot = g_ctx.hotNext;
    g_ctx.hotNext = 0;
    g_ctx.controls.clear();
    g_ctx.draw.reset(Rect(0.f, 0.f, width, height));
}

void endFrame() {
    if (!g_ctx.input.down) g_ctx.active = 0;
}

uint32_t id(const char* str) {
    uint32_t h = 2166136261u;
    for (const char* p = str; *p; ++p) {
        h ^= (uint32_t)(uint8_t)*p;
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static AnimState& state(uint32_t widget, int slot) {
    return g_ctx.anims[((uint64_t)widget << 8) | (uint64_t)(uint8_t)slot];
}

float anim(uint32_t widget, int slot, float target, float speed) {
    AnimState& s = state(widget, slot);
    if (!s.initialized) {
        s.initialized = true;
        s.value = target;
        return s.value;
    }
    s.value = core::approach(s.value, target, speed, g_ctx.dt);
    if (std::fabs(s.value - target) < 0.0005f) s.value = target;
    return s.value;
}

bool hovered(uint32_t widget, const Rect& r) {
    bool inside = r.contains(g_ctx.input.mouse) && r.clipTo(g_ctx.draw.currentClip()).contains(g_ctx.input.mouse);
    if (inside && (g_ctx.active == 0 || g_ctx.active == widget)) g_ctx.hotNext = widget;
    return inside && g_ctx.hot == widget;
}

bool over_control(const Vec2& p) {
    return std::any_of(g_ctx.controls.begin(), g_ctx.controls.end(), [&](const Rect& r) { return r.contains(p); });
}

bool clicked(uint32_t widget, const Rect& r) {
    g_ctx.controls.push_back(r);
    bool over = hovered(widget, r);
    if (over && g_ctx.input.pressed) g_ctx.active = widget;
    if (g_ctx.active == widget && g_ctx.input.released) {
        g_ctx.active = 0;
        return over;
    }
    return false;
}

void text(gfx::Font& font, const Rect& box, const char* str, const Col& col, AlignH h, AlignV v, float tracking) {
    if (!str || !*str) return;
    float w = font.measure(str);
    if (tracking != 0.f) {
        int count = 0;
        for (int i = 0; str[i];) { gfx::Font::decode(str, i); ++count; }
        if (count > 0) w += tracking * (count - 1);
    }

    float x = box.x;
    if (h == AlignH::Center) x = box.x + (box.w - w) * 0.5f;
    else if (h == AlignH::Right) x = box.r() - w;

    float y = box.y;
    if (v == AlignV::Middle) y = box.y + (box.h - (font.ascent() + font.descent())) * 0.5f;
    else if (v == AlignV::Bottom) y = box.b() - (font.ascent() + font.descent());

    g_ctx.draw.text(&font, Vec2(font.snap(x), font.snap(y)), col, str, tracking);
}

}
