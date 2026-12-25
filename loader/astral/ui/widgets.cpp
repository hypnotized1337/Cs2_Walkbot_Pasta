#include "ui/widgets.h"

#include <cmath>

namespace ui {

static float star_hash(const int index, const int salt) {
    const float value = std::sin((float)index * 127.1f + (float)salt * 311.7f) * 43758.5453f;
    return value - std::floor(value);
}

// Two crossed strokes with a brighter, shorter core, like the menu header. Strokes are antialiased by the shader;
// raw triangles are not, and broke up into stray pixels at this size.
static void sparkle(const Vec2& c, float radius, const Col& color) {
    const float core = radius * 0.45f;
    dl().line(Vec2(c.x, c.y - radius), Vec2(c.x, c.y + radius), 0.55f, color.alpha(0.6f));
    dl().line(Vec2(c.x - radius, c.y), Vec2(c.x + radius, c.y), 0.55f, color.alpha(0.6f));
    dl().line(Vec2(c.x, c.y - core), Vec2(c.x, c.y + core), 1.1f, color);
    dl().line(Vec2(c.x - core, c.y), Vec2(c.x + core, c.y), 1.1f, color);
}

// Slow star drift between the header text and the close button. Three size layers, hashed positions and phases
// keep the field identical every launch; the quiet/right limits keep stars off the lettering and the window chrome.
static void headerStars(const Rect& area, float quiet, float right, float time) {
    if (right - quiet < 28.f) return;

    dl().pushClip(area);
    constexpr int kStarCount = 34;
    for (int i = 0; i < kStarCount; ++i) {
        const int layer = i % 3;
        const float radius = layer == 0 ? 0.8f + star_hash(i, 3) * 0.7f
                            : layer == 1 ? 1.5f + star_hash(i, 3) * 0.9f
                                         : 2.3f + star_hash(i, 3) * 1.3f;
        const float speed = 2.2f + (float)layer * 2.0f + star_hash(i, 4) * 2.2f;
        const float xRel = std::fmod(star_hash(i, 1) * area.w + time * speed, area.w);
        const float x = area.x + xRel;
        const float y = area.y + 4.f + star_hash(i, 2) * (area.h - 10.f) +
                        std::sin(time * 0.5f + star_hash(i, 5) * 6.2831853f) * 1.1f;
        const float twinkle = 0.62f + 0.38f * std::sin(time * 1.35f + star_hash(i, 6) * 6.2831853f);
        const float edge = std::clamp((std::min)(xRel, area.w - xRel) / 12.f, 0.f, 1.f);
        const float alpha = (layer == 0 ? 64.f : layer == 1 ? 90.f : 118.f) * twinkle * edge *
                            std::clamp((x - quiet) / 22.f, 0.f, 1.f) *
                            std::clamp((right - x) / 26.f, 0.f, 1.f);
        if (alpha < 8.f) continue;

        if (layer == 2) dl().circle(Vec2(x, y), radius * 0.8f, Col::hex(0xDCD6FF, alpha / 255.f * 0.14f));
        sparkle(Vec2(x, y), radius, Col::hex(0xF8F5FF, alpha / 255.f));
    }
    dl().popClip();
}

void titleBar(const Rect& panel, float barHeight, const char* title, const char* section, float time) {
    Theme& t = theme();
    const Rect bar(panel.x, panel.y, panel.w, barHeight);
    // The menu darkens the lavender accent at both ends so the white title and tab glyphs keep their contrast.
    const Col left(t.accent.r * 0.56f, t.accent.g * 0.56f, t.accent.b * 0.56f, 1.f);
    const Col right(t.accent.r * 0.30f, t.accent.g * 0.30f, t.accent.b * 0.30f, 1.f);
    dl().gradientHMasked(bar, left, right, panel, t.radius);

    const float titleW = fonts().title.measure(title);
    const float sectionX = bar.x + 17.f + titleW + 14.f;
    const float sectionW = fonts().body.measure(section);
    headerStars(bar, sectionX + sectionW + 10.f, panel.r() - 48.f, time);

    ui::text(fonts().title, Rect(bar.x + 17.f, bar.y, titleW + 2.f, barHeight), title, Col::hex(0xFFFFFF),
             AlignH::Left, AlignV::Middle);
    ui::text(fonts().body, Rect(sectionX, bar.y, sectionW + 2.f, barHeight), section,
             Col::hex(0xFFFFFF, 190.f / 255.f), AlignH::Left, AlignV::Middle);
}

bool closeButton(const char* name, const Rect& r) {
    const uint32_t wid = id(name);
    const bool over = hovered(wid, r);
    const bool result = clicked(wid, r);
    const float hoverT = core::easeOutCubic(anim(wid, 0, over ? 1.f : 0.f, 16.f));

    if (hoverT > 0.01f)
        dl().rect(r.shrink(1.f), Col::hex(0xFFFFFF, 0.12f * hoverT), 5.f);

    const Vec2 c = r.center();
    const float s = 4.2f;
    const Col line = Col::hex(0xFFFFFF, 0.78f + 0.22f * hoverT);
    dl().line(Vec2(c.x - s, c.y - s), Vec2(c.x + s, c.y + s), 1.6f, line);
    dl().line(Vec2(c.x + s, c.y - s), Vec2(c.x - s, c.y + s), 1.6f, line);
    return result;
}

void card(const Rect& r) {
    Theme& t = theme();
    dl().rect(r, t.panel, t.radius);
    dl().border(r.shrink(0.5f), t.border, 1.f, t.radius - 0.5f);
}

bool textLink(const char* name, const Rect& r, const char* label, const AlignH align) {
    const uint32_t wid = id(name);
    const bool result = clicked(wid, r);
    const float hoverT = core::easeOutCubic(anim(wid, 0, hovered(wid, r) ? 1.f : 0.f, 16.f));
    gfx::Font& font = fonts().detail;
    const Col col = mix_col(theme().accent, theme().text, hoverT);
    ui::text(font, r, label, col, align);

    const float width = font.measure(label);
    const float x = align == AlignH::Right ? r.r() - width : align == AlignH::Center ? r.center().x - width * 0.5f : r.x;
    const float y = std::floor(r.center().y + 7.f);
    dl().rect(Rect(x, y, width, 1.f), col.alpha(0.35f + 0.65f * hoverT));
    return result;
}

bool button(const char* name, const Rect& r, const char* label, bool primary, bool enabled) {
    Theme& t = theme();
    const uint32_t wid = id(name);
    const bool over = enabled && hovered(wid, r);
    const bool result = enabled && clicked(wid, r);
    const float hoverT = core::easeOutCubic(anim(wid, 0, over ? 1.f : 0.f, 16.f));
    const float pressT = anim(wid, 1, (over && g().input.down) ? 1.f : 0.f, 26.f);
    const float radius = 6.f;

    Col ink;
    if (primary) {
        const Col base = enabled ? t.accent : mix_col(t.accent, t.panel, 0.55f);
        Col fill = mix_col(base, Col::hex(0xFFFFFF), 0.12f * hoverT);
        fill = mix_col(fill, Col::hex(0x000000), 0.18f * pressT);
        if (enabled && hoverT > 0.01f)
            dl().shadow(r.shrink(2.f), t.accent.alpha(0.18f * hoverT), 10.f, radius, Vec2(0.f, 2.f));
        dl().rect(r, fill, radius);
        dl().border(r.shrink(0.5f), mix_col(t.accent, Col::hex(0xFFFFFF), 0.18f + 0.16f * hoverT), 1.f,
                    radius - 0.5f);
        ink = enabled ? t.ink : t.ink.alpha(0.55f);
    } else {
        Col fill = mix_col(t.frame, t.frameHover, hoverT);
        fill = mix_col(fill, t.frameActive, pressT);
        if (!enabled) fill = fill.alpha(0.62f);
        dl().rect(r, fill, radius);
        dl().border(r.shrink(0.5f), mix_col(t.border, t.borderLight, hoverT), 1.f, radius - 0.5f);
        ink = enabled ? t.text : t.textDim;
    }

    ui::text(fonts().body, Rect(r.x, r.y + pressT * 0.8f, r.w, r.h), label, ink, AlignH::Center, AlignV::Middle);
    return result;
}

void ringBase(const Vec2& center, float radius, const Col& tint) {
    const Rect badge(center.x - radius, center.y - radius, radius * 2.f, radius * 2.f);
    dl().shadow(badge.shrink(4.f), tint.alpha(0.16f), 22.f, radius, Vec2());
    dl().circle(center, radius, Col::hex(0x23232C));
    dl().arc(center, radius, 3.f, 0.f, core::kPi * 2.f, tint.alpha(0.18f));
}

void spinner(const Vec2& center, float radius, float thickness, float time) {
    // The arc breathes between a short and a long sweep while it turns, so a long wait never looks frozen.
    const float start = time * 4.2f;
    const float sweep = core::kPi * (0.62f + 0.34f * std::sin(time * 2.1f));
    dl().arc(center, radius, thickness, start, start + sweep, theme().accent);
}

void checkGlyph(const Vec2& center, float radius, float thickness, float progress, const Col& col) {
    const Vec2 a(center.x - radius * 0.38f, center.y + radius * 0.02f);
    const Vec2 b(center.x - radius * 0.10f, center.y + radius * 0.30f);
    const Vec2 c(center.x + radius * 0.40f, center.y - radius * 0.28f);
    const float first = core::clamp01(progress / 0.42f);
    const float second = core::clamp01((progress - 0.42f) / 0.58f);
    if (first > 0.f) dl().line(a, Vec2(a.x + (b.x - a.x) * first, a.y + (b.y - a.y) * first), thickness, col);
    if (second > 0.f) dl().line(b, Vec2(b.x + (c.x - b.x) * second, b.y + (c.y - b.y) * second), thickness, col);
}

void checkMark(const Vec2& center, float radius, float progress) {
    Theme& t = theme();
    const float ring = core::easeOutCubic(core::clamp01(progress / 0.55f));
    ringBase(center, radius, t.accent);
    dl().arc(center, radius, 3.f, -core::kPi * 0.5f, -core::kPi * 0.5f + ring * core::kPi * 2.f, t.accent);
    checkGlyph(center, radius, 3.4f, (progress - 0.18f) / 0.57f, t.text);
}

void alertGlyph(const Vec2& center, float radius, float thickness, const Col& col) {
    dl().line(Vec2(center.x, center.y - radius * 0.42f), Vec2(center.x, center.y + radius * 0.10f), thickness, col);
    dl().circle(Vec2(center.x, center.y + radius * 0.42f), thickness * 0.58f, col);
}

}
