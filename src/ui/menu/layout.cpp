#include <stdafx.hpp>
#include <render/presentation.hpp>
#include <game/input/bindings.hpp>
#include <config/hotkeys.hpp>
#include <features/visuals/visuals.hpp>
#include <features/visuals/hitsound.hpp>
#include <features/chams/preview.hpp>
#include <features/chams/renderer.hpp>
#include <render/text/localization.hpp>
#include <ui/menu/menu.hpp>
#include <ui/overlay/input.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <ui/menu/internal.hpp>
#include <ui/overlay/overlay.hpp>

namespace ui::menu::detail
{
[[nodiscard]] ImVec4 menu_color(const render::draw::rgba color)
{
    return {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
}

void synchronize_menu_palette()
{
    // The menu previously shipped with a violet accent and translucent blue-black surfaces. Existing installs carry
    // those exact values in their live config, so upgrade only the untouched legacy default; a palette the user has
    // actually customised is never overwritten.
    auto& palette = config::general_settings.palette;
    const auto legacy_default = palette.background.r == 13 && palette.background.g == 13 &&
                                palette.background.b == 18 && palette.background.a == 217 &&
                                palette.panel.r == 20 && palette.panel.g == 20 && palette.panel.b == 26 &&
                                palette.panel.a == 179 && palette.card.r == 28 && palette.card.g == 28 &&
                                palette.card.b == 36 && palette.card.a == 153 && palette.popup.r == 13 &&
                                palette.popup.g == 13 && palette.popup.b == 18 && palette.popup.a == 199 &&
                                palette.accent.r == 124 && palette.accent.g == 58 && palette.accent.b == 237 &&
                                palette.accent.a == 255 && palette.text.r == 248 && palette.text.g == 248 &&
                                palette.text.b == 242 && palette.text.a == 255 && palette.muted_text.r == 161 &&
                                palette.muted_text.g == 161 && palette.muted_text.b == 170 &&
                                palette.muted_text.a == 255 && palette.border.r == 255 && palette.border.g == 255 &&
                                palette.border.b == 255 && palette.border.a == 15 && palette.hover.r == 255 &&
                                palette.hover.g == 255 && palette.hover.b == 255 && palette.hover.a == 20;
    if (legacy_default)
        palette = config::general_profile::interface_palette{};

    k_bg_base = menu_color(palette.background);
    k_bg_panel = menu_color(palette.panel);
    k_bg_card = menu_color(palette.card);
    k_bg_popup = menu_color(palette.popup);
    k_bg_hover = menu_color(palette.hover);
    k_accent = menu_color(palette.accent);
    k_text_main = menu_color(palette.text);
    k_text_muted = menu_color(palette.muted_text);
    k_border = menu_color(palette.border);
    k_border_light = k_border;
    k_border_light.w = std::min(1.0f, k_border.w * 2.0f);
#if defined(VESTA_ASTRAL_MENU)
    // The Astral shell has its own semantic roles. Feed the live user palette into them instead of rebuilding
    // make_custom_palette(), whose surface defaults would silently discard the Surfaces controls every frame.
    astral::palette_t surfaces{};
    surfaces.window_bg = k_bg_base;
    surfaces.panel = k_bg_panel;
    surfaces.card = k_bg_card;
    surfaces.popup = k_bg_popup;
    surfaces.frame = k_bg_panel;
    surfaces.frame_hover = k_bg_hover;
    surfaces.frame_active = mix(k_bg_hover, k_accent, 0.08f);
    surfaces.dropdown = k_bg_popup;
    surfaces.popup_border = k_border;
    surfaces.tooltip = k_bg_popup;
    surfaces.text = k_text_main;
    surfaces.text_soft = k_text_main;
    surfaces.text_hover = k_text_main;
    surfaces.text_dim = k_text_muted;
    surfaces.grip = k_text_muted;
    astral::widgets::set_surfaces(surfaces);
    k_line = k_border_light;
#endif

}

#if defined(VESTA_ASTRAL_MENU)
astral_style_scope::astral_style_scope() : m_saved(ImGui::GetStyle())
{
    astral::widgets::set_accent(k_accent, k_accent);
    astral::widgets::init_style();
    auto& style = ImGui::GetStyle();
    style.FontScaleDpi = m_saved.FontScaleDpi;
    style.FontScaleMain = m_saved.FontScaleMain;
    style.Alpha = m_saved.Alpha;
    style.DisabledAlpha = m_saved.DisabledAlpha;
    style.ScrollbarSize = 3.0f;
    const auto& palette = astral::widgets::get().pal;
    style.Colors[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    style.Colors[ImGuiCol_ScrollbarGrab] = palette.accent;
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = palette.accent_top;
    style.Colors[ImGuiCol_ScrollbarGrabActive] = palette.accent_end;
    style.Colors[ImGuiCol_Separator] = palette.frame;
    style.Colors[ImGuiCol_SeparatorHovered] = palette.accent_top;
    style.Colors[ImGuiCol_SeparatorActive] = palette.accent;
}

astral_style_scope::~astral_style_scope()
{
    ImGui::GetStyle() = m_saved;
}
#endif

[[nodiscard]] float current_menu_scale(const float display_width, const float display_height)
{
    const auto requested = std::clamp(config::general_settings.menu_scale, 0.50f, 1.50f);
    const auto fit = std::min(display_width / k_menu_width, display_height / k_menu_surface_height);
    return std::min(requested, std::max(0.35f, fit));
}

[[nodiscard]] ImVec2 menu_transform_origin(const float display_width, const float display_height)
{
    return {display_width * 0.5f, display_height * 0.5f};
}

[[nodiscard]] ImVec2 initial_menu_layout_position(const float display_width, const float display_height)
{
    return {(display_width - k_menu_width) * 0.5f, (display_height - k_menu_surface_height) * 0.5f};
}

[[nodiscard]] bool belongs_to_menu(ImGuiWindow* window)
{
    for (auto* current = window; current;
         current = current->ParentWindow ? current->ParentWindow
                                        : (current->Flags & ImGuiWindowFlags_Tooltip) ? current->ParentWindowInBeginStack : nullptr)
    {
        const auto name = std::string_view{current->Name ? current->Name : ""};
        if (name == "##vesta_native_menu" || name == "##vesta_astral_menu" || name == "##esp_visual_editor" ||
            name == "##vesta_guide" || name == "##vesta_guide_dim")
            return true;
    }
    return false;
}

void scale_menu_draw_lists(const ImVec2 origin, const float scale)
{
    if (std::abs(scale - 1.0f) < 0.0001f || !GImGui)
        return;

    for (auto* window : GImGui->Windows)
    {
        if (!window || window->LastFrameActive != GImGui->FrameCount || !belongs_to_menu(window) || !window->DrawList)
        {
            continue;
        }

        for (auto& vertex : window->DrawList->VtxBuffer)
        {
            vertex.pos.x = origin.x + (vertex.pos.x - origin.x) * scale;
            vertex.pos.y = origin.y + (vertex.pos.y - origin.y) * scale;
        }
        for (auto& command : window->DrawList->CmdBuffer)
        {
            command.ClipRect.x = origin.x + (command.ClipRect.x - origin.x) * scale;
            command.ClipRect.y = origin.y + (command.ClipRect.y - origin.y) * scale;
            command.ClipRect.z = origin.x + (command.ClipRect.z - origin.x) * scale;
            command.ClipRect.w = origin.y + (command.ClipRect.w - origin.y) * scale;
        }
    }
}

[[nodiscard]] ImVec2 settings_bounds_min()
{
    return g_settings_bounds_override ? g_settings_bounds_min : g_menu_min;
}

[[nodiscard]] ImVec2 settings_bounds_max()
{
    return g_settings_bounds_override ? g_settings_bounds_max : g_menu_max;
}

ImU32 packed(const ImVec4& color)
{
    auto adjusted = color;
    adjusted.w = std::clamp(adjusted.w * g_widget_alpha, 0.0f, 1.0f);
    return ImGui::ColorConvertFloat4ToU32(adjusted);
}

ImVec4 to_imvec(const render::draw::rgba& color)
{
    return {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
}

float approach(float current, float target, float duration)
{
    // Capped at one 60 Hz frame. The frame that builds a freshly switched page runs long, and letting that single frame
    // advance the whole step made every ease on that page -- card heights above all -- jump ahead in one go, on exactly
    // the pages (Aimbot, Triggerbot) whose cards change size when the weapon group changes.
    const auto frame = std::min(ImGui::GetIO().DeltaTime, 1.0f / 60.0f);
    const auto step = duration > 0.0f ? frame / duration : 1.0f;
    return current + (target - current) * std::clamp(step, 0.0f, 1.0f);
}

ImVec4 mix(const ImVec4& from, const ImVec4& to, float amount)
{
    return {from.x + (to.x - from.x) * amount, from.y + (to.y - from.y) * amount, from.z + (to.z - from.z) * amount,
            from.w + (to.w - from.w) * amount};
}

float animate_state(std::unordered_map<ImGuiID, float>& animations, ImGuiID id, bool enabled, float duration)
{
    auto& value = animations[id];
    value = approach(value, enabled ? 1.0f : 0.0f, duration);
    return value;
}

float animate_selection(ImGuiID id, bool active)
{
    auto& value = g_active_animations[id];
    if (!active)
    {
        value = 0.0f;
        return value;
    }

    value = approach(value, 1.0f, 0.10f);
    if (value > 0.995f)
        value = 1.0f;
    return value;
}

void spring_to(float& position, float& velocity, float target)
{
    const auto delta_time = std::min(ImGui::GetIO().DeltaTime, 1.0f / 30.0f);
    constexpr auto stiffness = 430.0f;
    constexpr auto damping = 24.0f;
    velocity += (target - position) * stiffness * delta_time;
    velocity *= std::exp(-damping * delta_time);
    position += velocity * delta_time;

    if (std::abs(target - position) < 0.0005f && std::abs(velocity) < 0.005f)
    {
        position = target;
        velocity = 0.0f;
    }
}

void pointer_cursor_if_hovered()
{
    if (ImGui::IsItemHovered())
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
}

void soft_shadow(ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding, ImVec2 offset, float spread, ImVec4 tint,
                 float strength)
{
    constexpr int layers = 18;
    for (int layer = layers; layer >= 1; --layer)
    {
        const auto outer = static_cast<float>(layer) / layers;
        const auto expansion = spread * outer;
        const auto falloff = 1.0f - outer;
        auto color = tint;
        color.w = strength * (0.012f + falloff * falloff * 0.075f);
        draw->AddRectFilled({min.x + offset.x - expansion, min.y + offset.y - expansion},
                            {max.x + offset.x + expansion, max.y + offset.y + expansion}, packed(color),
                            rounding + expansion);
    }
}

void add_vertical_gradient_rounded(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 top, ImU32 bottom, float rounding,
                                   ImDrawFlags corners)
{
    const auto top_alpha = static_cast<float>((top >> IM_COL32_A_SHIFT) & 0xff);
    if (top_alpha <= 0.0f)
    {
        return;
    }

    draw->PathRect(min, max, rounding, corners);
    const auto first = draw->VtxBuffer.Size;
    draw->PathFillConvex(top);
    const auto last = draw->VtxBuffer.Size;

    const auto bottom_alpha = static_cast<float>((bottom >> IM_COL32_A_SHIFT) & 0xff);
    const auto span = std::max(1.0f, max.y - min.y);
    const auto tr = (top >> IM_COL32_R_SHIFT) & 0xff;
    const auto tg = (top >> IM_COL32_G_SHIFT) & 0xff;
    const auto tb = (top >> IM_COL32_B_SHIFT) & 0xff;
    for (int i = first; i < last; ++i)
    {
        auto& vertex = draw->VtxBuffer[i];
        const auto t = std::clamp((vertex.pos.y - min.y) / span, 0.0f, 1.0f);
        const auto desired = top_alpha + (bottom_alpha - top_alpha) * t;
        // Existing alpha already carries the AA fringe (0 on the edge, top_alpha
        // inside); scale it toward the desired per-row alpha to keep the fringe.
        const auto existing = static_cast<float>((vertex.col >> IM_COL32_A_SHIFT) & 0xff);
        const auto alpha = static_cast<int>(std::clamp(existing * (desired / top_alpha), 0.0f, 255.0f));
        vertex.col = IM_COL32(tr, tg, tb, alpha);
    }
}

void add_linear_gradient_rounded(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 from, ImU32 to, float rounding,
                                 ImDrawFlags corners, bool horizontal)
{
    draw->PathRect(min, max, rounding, corners);
    const auto first = draw->VtxBuffer.Size;
    draw->PathFillConvex(IM_COL32_WHITE);
    const auto last = draw->VtxBuffer.Size;
    const auto span = std::max(1.0f, horizontal ? max.x - min.x : max.y - min.y);
    const auto channel = [](ImU32 value, int shift) { return static_cast<float>((value >> shift) & 0xff); };
    for (int index = first; index < last; ++index)
    {
        auto& vertex = draw->VtxBuffer[index];
        const auto coordinate = horizontal ? vertex.pos.x - min.x : vertex.pos.y - min.y;
        const auto t = std::clamp(coordinate / span, 0.0f, 1.0f);
        const auto coverage = channel(vertex.col, IM_COL32_A_SHIFT) / 255.0f;
        const auto lerp_channel = [&](int shift)
        {
            return static_cast<int>(
                std::clamp(channel(from, shift) + (channel(to, shift) - channel(from, shift)) * t, 0.0f, 255.0f));
        };
        vertex.col =
            IM_COL32(lerp_channel(IM_COL32_R_SHIFT), lerp_channel(IM_COL32_G_SHIFT), lerp_channel(IM_COL32_B_SHIFT),
                     static_cast<int>(lerp_channel(IM_COL32_A_SHIFT) * coverage));
    }
}

void push_menu_font(render::draw::font* font)
{
#if defined(VESTA_ASTRAL_MENU)
    if (auto* inter = astral::widgets::get().fonts.regular)
    {
        ImGui::PushFont(inter, astral::widgets::get().m.font_body);
        return;
    }
#endif
    if (font && font->im_font)
    {
        ImGui::PushFont(font->im_font, font->font_size);
    }
    else
    {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase);
    }
}

std::size_t utf8_decode(const char* begin, const char* end, unsigned int& out)
{
    const auto lead = static_cast<unsigned char>(*begin);
    const auto available = static_cast<std::size_t>(end - begin);

    std::size_t length{1};
    unsigned int codepoint{lead};

    if (lead >= 0xf0)
    {
        length = 4;
        codepoint = lead & 0x07u;
    }
    else if (lead >= 0xe0)
    {
        length = 3;
        codepoint = lead & 0x0fu;
    }
    else if (lead >= 0xc0)
    {
        length = 2;
        codepoint = lead & 0x1fu;
    }

    if (length > available)
    {
        out = lead;
        return 1;
    }

    for (std::size_t i = 1; i < length; ++i)
    {
        const auto continuation = static_cast<unsigned char>(begin[i]);
        if ((continuation & 0xc0) != 0x80)
        {
            out = lead;
            return 1;
        }

        codepoint = (codepoint << 6) | (continuation & 0x3fu);
    }

    out = codepoint;
    return length;
}

void draw_section_title(ImDrawList* draw, ImVec2 position, float line_end_x, std::string_view title, bool uppercase)
{
#if defined(VESTA_ASTRAL_MENU)
    static_cast<void>(uppercase);
    const auto& context = astral::widgets::get();
    draw->PushClipRect(position, {line_end_x, position.y + 24.0f}, true);
    draw->AddText(context.fonts.bold, 18.0f, position, packed(context.pal.text), title.data(), title.data() + title.size());
    draw->PopClipRect();
#else

    const auto* title_wrapper = render::fonts().menu_semibold_13;
    auto* title_font = title_wrapper && title_wrapper->im_font ? title_wrapper->im_font : ImGui::GetFont();
    const auto title_size = title_wrapper && title_wrapper->im_font ? title_wrapper->font_size : ImGui::GetFontSize();

    auto title_x = position.x;
    for (std::size_t i = 0; i < title.size();)
    {
        unsigned int codepoint{};
        const auto* begin = title.data() + i;
        i += utf8_decode(begin, title.data() + title.size(), codepoint);
        const auto* end = title.data() + i;

        if (uppercase)
        {
            if (codepoint >= 'a' && codepoint <= 'z')
                codepoint -= 0x20;
            else if (codepoint >= 0x430 && codepoint <= 0x44f)
                codepoint -= 0x20; // lower-case Cyrillic
            else if (codepoint == 0x451)
                codepoint = 0x401; // Cyrillic yo
        }

        title_font->RenderChar(draw, title_size, {title_x, position.y}, IM_COL32(255, 255, 255, 217),
                               static_cast<ImWchar>(codepoint));
        title_x += title_font->CalcTextSizeA(title_size, FLT_MAX, 0.0f, begin, end).x + 1.5f;
    }

    const auto line_start = ImVec2{title_x + 10.5f, position.y + title_size * 0.5f};
    if (line_start.x < line_end_x)
    {
        draw->AddRectFilledMultiColor(line_start, {line_end_x, line_start.y + 1.0f}, packed(k_border_light),
                                      IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), packed(k_border_light));
    }
#endif
}

namespace
{
// A row's tooltip hit box and the label it resolved to. This is a stack, not a single slot, because a settings popup
// is submitted between its row's begin_row and end_row, so inner rows are live while the outer row is still open.
struct row_tip_row_t
{
    const char* text = nullptr;
    bool immediate = false;
    bool hovered = false;
    ImGuiID id = 0;
    std::size_t depth = 0; // g_row_start_y_stack size while this row is open, so end_row can pair with it
};

struct row_tip_state_t
{
    row_tip_lookup lookup = nullptr;
    const char* forced = nullptr;
    bool immediate = false;
    std::vector<std::string_view> panels;
    std::vector<row_tip_row_t> rows;
    ImGuiID timed_id = 0;
    float hover_time = 0.0f;
};

[[nodiscard]] row_tip_state_t& row_tips()
{
    static row_tip_state_t state;
    return state;
}

// 800 ms sits in the middle of the 700-1000 ms band the Walk Bot tooltips were specified with.
constexpr auto k_row_tip_delay = 0.8f;

// Control-index id per open row, so end_row can scroll and ring the row the finder jumped to.
std::vector<ImGuiID> g_row_ids{};

void show_row_tip(const row_tip_row_t& tip)
{
    auto& tips = row_tips();
    if (tip.text == nullptr || !tip.hovered)
    {
        if (tips.timed_id == tip.id)
            tips.timed_id = 0;
        return;
    }
    if (tips.timed_id != tip.id)
    {
        tips.timed_id = tip.id;
        tips.hover_time = 0.0f;
    }
    if (!tip.immediate)
    {
        // Timed here instead of through HoverDelayNormal: the hit box is not a button, so it never owns the hover id
        // that ImGui's own delay timer is keyed on.
        tips.hover_time += ImGui::GetIO().DeltaTime;
        if (tips.hover_time < k_row_tip_delay)
            return;
    }
    const auto* text = render::localization::tr(tip.text);
#if defined(VESTA_ASTRAL_MENU)
    astral::widgets::tooltip_now(text);
#else
    ImGui::SetTooltip("%s", text);
#endif
}

void push_row_tip(const char* label, const float row_top)
{
    auto& tips = row_tips();
    if (tips.lookup == nullptr && tips.forced == nullptr)
        return;
    auto* window = ImGui::GetCurrentWindow();
    const auto min = ImVec2{window->Pos.x + ImGui::GetWindowContentRegionMin().x, row_top};
    const auto max = ImVec2{window->Pos.x + ImGui::GetWindowContentRegionMax().x, row_top + k_row_height};
    row_tip_row_t tip{};
    tip.id = window->GetID("##row_tip");
    tip.depth = g_row_start_y_stack.size();
    // Never a button and never given overlap permission: it takes no click and never becomes the hover id, so the
    // control submitted after it keeps its own hover and press. This box only reports where the pointer is.
    ImGui::ItemAdd({min, max}, tip.id);
    tip.hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled |
                                      ImGuiHoveredFlags_AllowWhenOverlappedByItem);
    if (tips.forced != nullptr)
    {
        tip.text = tips.forced;
        tip.immediate = true;
    }
    else
    {
        tip.text = tips.lookup(tips.panels, label);
        tip.immediate = tips.immediate;
    }
    tips.rows.push_back(tip);
}
} // namespace

row_tip_scope::row_tip_scope(const row_tip_lookup lookup, const char* forced, const bool immediate)
{
    auto& tips = row_tips();
    previous_lookup_ = tips.lookup;
    previous_forced_ = tips.forced;
    previous_immediate_ = tips.immediate;
    tips.lookup = lookup;
    tips.forced = forced;
    tips.immediate = immediate;
}

row_tip_scope::~row_tip_scope()
{
    auto& tips = row_tips();
    tips.lookup = previous_lookup_;
    tips.forced = previous_forced_;
    tips.immediate = previous_immediate_;
}

row_tip_panel_scope::row_tip_panel_scope(const char* panel)
{
    // "text###id" rows keep their popup id stable while the text changes; only the text names the panel.
    const auto text = std::string_view{panel};
    const auto split = text.find("###");
    row_tips().panels.push_back(split == std::string_view::npos ? text : text.substr(0, split));
}

row_tip_panel_scope::~row_tip_panel_scope()
{
    auto& panels = row_tips().panels;
    if (!panels.empty())
        panels.pop_back();
}

void begin_row(const char* label, float control_width)
{
    // "text###id": the text is shown, the id keeps the row (and its popup) the same while the text changes.
    if (const auto* split = std::strstr(label, "###"))
    {
        ImGui::PushID(split + 3);
        thread_local std::string shown;
        shown.assign(label, split);
        label = shown.c_str();
    }
    else
        ImGui::PushID(label);
    const auto y = ImGui::GetCursorPosY();
    const auto row_top = ImGui::GetCursorScreenPos().y;
    g_row_start_y_stack.push_back(y);
    push_row_tip(label, row_top);
    g_row_ids.push_back(control_index::record_row(label, row_tips().panels));
    ImGui::SetCursorPosY(y + 5.0f);
    const auto* translated = render::localization::tr(label);
    const auto text_min = ImGui::GetCursorScreenPos();
    const auto label_max_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - control_width - 7.0f;
    if (label_max_x > text_min.x)
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), text_min,
                                  {label_max_x, text_min.y + ImGui::GetTextLineHeight()}, label_max_x, translated,
                                  nullptr, nullptr);
    ImGui::SetCursorPos({ImGui::GetWindowContentRegionMax().x - control_width, y + 4.0f});
}

void clipped_row_text(const std::string_view text, const ImVec4 color)
{
    const auto minimum = ImGui::GetCursorScreenPos();
    const auto maximum_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const auto available = std::max(1.0f, maximum_x - minimum.x);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), minimum, {maximum_x, minimum.y + ImGui::GetTextLineHeight()},
                              maximum_x, text.data(), text.data() + text.size(), nullptr);
    ImGui::PopStyleColor();
    ImGui::InvisibleButton("##clipped_row_text", {available, ImGui::GetTextLineHeight()});
    if (ImGui::IsItemHovered() && ImGui::CalcTextSize(text.data(), text.data() + text.size()).x > available)
        ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data());
}

void end_row()
{
    if (g_row_start_y_stack.empty())
        return;
    const auto row_depth = g_row_start_y_stack.size();
    const auto row_start_y = g_row_start_y_stack.back();
    g_row_start_y_stack.pop_back();
    ImGui::SetCursorPosY(row_start_y);
    const auto registered_height = std::max(0.0f, k_row_height - ImGui::GetStyle().ItemSpacing.y);
    ImGui::Dummy({0.0f, registered_height});
    ImGui::PopID();
    const auto row_id = g_row_ids.empty() ? 0 : g_row_ids.back();
    if (!g_row_ids.empty())
        g_row_ids.pop_back();
    if (row_id != 0)
    {
        if (control_index::consume_focus(row_id))
            ImGui::SetScrollHereY(0.5f);
        const auto ring = control_index::ring_alpha(row_id);
        if (ring > 0.01f)
        {
            const auto* row_window = ImGui::GetCurrentWindow();
            // Nudged down a couple of pixels: the row's label and controls sit a little below the middle of the
            // registered height, so a box centred on that height read as riding high over the text.
            constexpr auto k_ring_offset_y = 4.0f;
            const auto min = ImVec2{ImGui::GetItemRectMin().x - 6.0f,
                                    ImGui::GetItemRectMin().y - 2.0f + k_ring_offset_y};
            const auto max = ImVec2{row_window->Pos.x + ImGui::GetWindowContentRegionMax().x + 6.0f,
                                    ImGui::GetItemRectMax().y + 2.0f + k_ring_offset_y};
            // The same flash the Astral rows wear: a filled accent wash plus a hard edge, blinking on and off. A
            // hairline outline on its own was too quiet to notice on a page that was just switched in.
            auto wash = k_accent;
            wash.w = 0.26f * ring;
            auto edge = k_accent;
            edge.w = 0.95f * ring;
            row_window->DrawList->AddRectFilled(min, max, packed(wash), 4.0f);
            row_window->DrawList->AddRect(min, max, packed(edge), 4.0f, 0, 2.0f);
        }
    }
    // Shown after the control so the Astral tooltip replaces any debug-path one drawn during the row rather than
    // stacking a second frame on top of it.
    auto& tips = row_tips();
    if (!tips.rows.empty() && tips.rows.back().depth == row_depth)
    {
        const auto tip = tips.rows.back();
        tips.rows.pop_back();
        show_row_tip(tip);
    }
}

std::string key_name(int key)
{
    switch (key)
    {
        case 0:
            return render::localization::tr("None");
        case VK_LBUTTON:
            return "M1";
        case VK_RBUTTON:
            return "M2";
        case VK_MBUTTON:
            return "M3";
        case VK_XBUTTON1:
            return "M4";
        case VK_XBUTTON2:
            return "M5";
        case VK_SHIFT:
        case VK_LSHIFT:
            return "LEFT SHIFT";
        case VK_RSHIFT:
            return "RIGHT SHIFT";
        case VK_CONTROL:
        case VK_LCONTROL:
            return "LEFT CTRL";
        case VK_RCONTROL:
            return "RIGHT CTRL";
        case VK_MENU:
        case VK_LMENU:
            return "LEFT ALT";
        case VK_RMENU:
            return "RIGHT ALT";
        case VK_SPACE:
            return "SPACE";
        case VK_INSERT:
            return "INSERT";
        case VK_DELETE:
            return "DELETE";
        case VK_HOME:
            return "HOME";
        case VK_END:
            return "END";
        case VK_PRIOR:
            return "PAGE UP";
        case VK_NEXT:
            return "PAGE DOWN";
        case VK_TAB:
            return "TAB";
        case VK_RETURN:
            return "ENTER";
        case VK_BACK:
            return "BACKSPACE";
        case VK_CAPITAL:
            return "CAPS LOCK";
        case VK_NUMLOCK:
            return "NUM LOCK";
        case VK_SCROLL:
            return "SCROLL LOCK";
        case VK_PAUSE:
            return "PAUSE";
        case VK_UP:
            return "UP";
        case VK_DOWN:
            return "DOWN";
        case VK_LEFT:
            return "LEFT";
        case VK_RIGHT:
            return "RIGHT";
        default:
            if (key >= '0' && key <= '9')
                return std::string(1, static_cast<char>(key));
            if (key >= 'A' && key <= 'Z')
                return std::string(1, static_cast<char>(key));
            if (key >= VK_F1 && key <= VK_F24)
                return std::format("F{}", key - VK_F1 + 1);
            if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
                return std::format("NUM {}", key - VK_NUMPAD0);
            wchar_t wide_name[64]{};
            const auto scan = ::MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
            if (scan &&
                ::GetKeyNameTextW(static_cast<LONG>(scan << 16), wide_name, static_cast<int>(std::size(wide_name))) > 0)
            {
                char utf8[128]{};
                const auto length = ::WideCharToMultiByte(CP_UTF8, 0, wide_name, -1, utf8,
                                                          static_cast<int>(std::size(utf8)), nullptr, nullptr);
                if (length > 1)
                    return std::string(utf8, length - 1);
            }
            return std::format("KEY {}", key);
    }
}

[[nodiscard]] bool bind_input_is_down()
{
    for (int button = 0; button < 5; ++button)
    {
        if (ImGui::IsMouseDown(button))
            return true;
    }
    for (int key = 1; key < 256; ++key)
    {
        const auto imgui_key = ui::key_from_virtual_key(key);
        if (imgui_key != ImGuiKey_None && ImGui::IsKeyDown(imgui_key))
            return true;
    }
    return false;
}

[[nodiscard]] int pressed_bind_key()
{
    constexpr int mouse_keys[]{VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    for (int button = 0; button < static_cast<int>(std::size(mouse_keys)); ++button)
    {
        if (ImGui::IsMouseClicked(button, false))
            return mouse_keys[button];
    }

    for (int key = 1; key < 256; ++key)
    {
        const auto imgui_key = ui::key_from_virtual_key(key);
        if (imgui_key != ImGuiKey_None && ImGui::IsKeyPressed(imgui_key, false))
            return key;
    }
    return 0;
}

config::visual_profile::player::info_flags::style&
selected_info_flag_style(config::visual_profile::player::info_flags& flags, int selected)
{
    switch (std::clamp(selected, 0, 8))
    {
        case 0:
            return flags.money_style;
        case 1:
            return flags.armor_style;
        case 2:
            return flags.kit_style;
        case 3:
            return flags.scoped_style;
        case 4:
            return flags.defusing_style;
        case 5:
            return flags.flashed_style;
        case 6:
            return flags.ping_style;
        case 7:
            return flags.distance_style;
        default:
            return flags.bomb_damage_style;
    }
}

[[nodiscard]] int chams_material_row_count(const config::visual_profile::chams::material& m)
{
    constexpr auto common = 3; // material, colour, wireframe
    switch (m.type)
    {
        case config::visual_profile::chams::shaded:
            return common + 2;
        case config::visual_profile::chams::glow:
            return common + 1;
        case config::visual_profile::chams::glow_outline:
            return common + 3;
        case config::visual_profile::chams::iridescent:
            return common + 2;
        case config::visual_profile::chams::water_flow:
            return common + 1;
        case config::visual_profile::chams::glossy:
            return common + 4;
        default:
            return common;
    }
}

void card_in_column(const char* id, const char* title, int rows, int column, callback_ref callback)
{
#if defined(VESTA_ASTRAL_MENU)
    column = std::clamp(column, 0, 1);
    const auto& context = astral::widgets::get();
    constexpr float header_height = 32.0f;
    const auto target_height = header_height + 22.0f + static_cast<float>(rows) * k_row_height;
    const auto card_id = ImGui::GetID(id);
    auto [it, inserted] = g_card_height_animations.try_emplace(card_id, target_height);
    if (!inserted)
        it->second = approach(it->second, target_height, 0.16f);
    // Left fractional on purpose: snapping the eased height to whole pixels stepped the cards down a row at a time
    // underneath the page pop, which is what made Aim and Trigger feel rougher than the tabs with fixed-height cards.
    const auto card_height = it->second;
    const auto card_min = ImVec2{g_cards_origin.x + column * (g_cards_width + 12.0f),
                                g_cards_origin.y + g_cards_y[column]};
    const auto card_max = card_min + ImVec2{g_cards_width, card_height};
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(card_min, card_max, packed(context.pal.panel), 6.0f);
    draw->AddRectFilled(card_min, {card_max.x, card_min.y + header_height}, packed(context.pal.card), 6.0f,
                        ImDrawFlags_RoundCornersTop);
    const auto* translated = render::localization::tr(title);
    const auto title_width = astral::draw::text_width(context.fonts.bold, 18.0f, translated);
    draw->PushClipRect(card_min, {card_max.x, card_min.y + header_height}, true);
    astral::draw::text_cap_centered(draw, context.fonts.bold, 18.0f,
                                   card_min.x + (g_cards_width - title_width) * 0.5f,
                                   card_min.y + header_height * 0.5f, packed(context.pal.text), translated);
    draw->PopClipRect();
    ImGui::SetCursorScreenPos(card_min + ImVec2{0, header_height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{14, 11});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{8, 10});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::BeginChild(id, {g_cards_width, card_height - header_height}, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    auto card_entry_id = ImGuiID{0};
    {
        const control_index::section_scope section{title};
        card_entry_id = control_index::section_id(title);
        callback();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    g_cards_y[column] += card_height + 12.0f;
    // The card body has no scroll range of its own, so a revealed row scrolls the page to the card instead, and a jump
    // at the card title scrolls to the card itself.
    const bool section_revealed = control_index::focus_section() == title;
    const bool section_jumped = control_index::consume_focus(card_entry_id);
    if (section_revealed || section_jumped)
        ImGui::SetScrollHereY(0.5f);
    // A card title the finder picked wears the same accent breath as a row, laid over its header band. A section is a
    // searchable control too -- "Triggerbot Core" is a name players look for, and until now the jump only scrolled it.
    const auto section_ring = control_index::ring_alpha(card_entry_id);
    if (section_ring > 0.01f)
    {
        auto wash = context.pal.accent;
        wash.w = 0.20f * section_ring;
        auto edge = context.pal.accent;
        edge.w = 0.95f * section_ring;
        const ImVec2 top{card_min.x + 1.0f, card_min.y + 1.0f};
        const ImVec2 bottom{card_max.x - 1.0f, card_min.y + header_height - 1.0f};
        draw->AddRectFilled(top, bottom, packed(wash), 5.0f, ImDrawFlags_RoundCornersTop);
        draw->AddRect(top, bottom, packed(edge), 5.0f, ImDrawFlags_RoundCornersTop, 2.0f);
    }
#else

    column = std::clamp(column, 0, 1);
    const auto card_id = ImGui::GetID(id);
    const auto card_min =
        ImVec2{g_cards_origin.x + column * (g_cards_width + 16.0f), g_cards_origin.y + g_cards_y[column]};
    ImGui::SetCursorScreenPos(card_min);
    // Source group box at 1.5x: 24px title band, 32px rows, a nine-pixel bottom inset.
    const auto target_height = 36.0f + rows * k_row_height;
    auto& card_height = g_card_height_animations[card_id];
    if (card_height <= 0.0f)
        card_height = target_height;
    card_height = approach(card_height, target_height, 0.40f);
    const auto card_max = ImVec2{card_min.x + g_cards_width, card_min.y + card_height};
    ImGui::PushStyleColor(ImGuiCol_ChildBg, k_bg_card);
    ImGui::PushStyleColor(ImGuiCol_Border, k_outline_dark);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14.0f, 10.0f});
    ImGui::BeginChild(id, {g_cards_width, card_height}, true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    auto* title_draw = ImGui::GetWindowDrawList();
    // The child's own border is the dark outer ring; this light inner ring completes the source group-box frame
    // without drawing outside the page clip (the first column and top row would otherwise lose their edge).
    title_draw->AddRect(card_min + ImVec2{1.0f, 1.0f}, card_max - ImVec2{1.0f, 1.0f}, packed(k_border), 5.0f, 0,
                        1.0f);
    auto* title_font = ImGui::GetFont();
    const auto title_size = ImGui::GetFontSize();
    auto title_text = std::string{render::localization::tr(title)};
    for (auto& character : title_text)
    {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    const auto title_width = title_font->CalcTextSizeA(title_size, FLT_MAX, 0.0f, title_text.c_str()).x;
    title_draw->AddText(title_font, title_size,
                        {card_min.x + (g_cards_width - title_width) * 0.5f, card_min.y + 5.0f},
                        packed(k_text_main), title_text.c_str());
    title_draw->AddLine({card_min.x + 3.0f, card_min.y + 28.0f}, {card_max.x - 3.0f, card_min.y + 28.0f},
                        packed(k_line), 1.0f);
    ImGui::Dummy({0.0f, title_size});
    ImGui::Dummy({0.0f, 3.0f});
    auto card_entry_id = ImGuiID{0};
    {
        const control_index::section_scope section{title};
        card_entry_id = control_index::section_id(title);
        callback();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    g_cards_y[column] += card_height + 14.0f;
    // Same rule for the legacy shell: the card body cannot scroll, so the page scrolls to the card.
    if (control_index::focus_section() == title || control_index::consume_focus(card_entry_id))
        ImGui::SetScrollHereY(0.5f);
#endif
}

void card(const char* id, const char* title, int rows, callback_ref callback)
{
    card_in_column(id, title, rows, g_cards_index++ % 2, callback);
}

bool tab_button(const char* label, bool active)
{
#if defined(VESTA_ASTRAL_MENU)
    const auto* text = render::localization::tr(label);
    const auto& palette = astral::widgets::get().pal;
    const auto size = ImVec2{ImGui::CalcTextSize(text).x + 20.0f, 28.0f};
    const auto clicked = ImGui::InvisibleButton(label, size);
    pointer_cursor_if_hovered();
    const auto id = ImGui::GetItemID();
    const auto hot = animate_state(g_hover_animations, id, ImGui::IsItemHovered(), 0.12f);
    const auto selected = animate_selection(id, active);
    const auto down = astral::widgets::animate(id, "press", ImGui::IsItemActive() ? 1.0f : 0.0f, 18.0f, 0.0f);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, packed(mix(palette.card, palette.frame_hover, hot)), 4.0f);
    if (selected > 0.01f)
    {
        auto tint = palette.accent;
        tint.w = 0.18f * selected;
        draw->AddRectFilled(min, max, packed(tint), 4.0f);
    }
    draw->AddText({min.x + 10.0f, min.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f + down},
                  packed(mix(palette.text_dim, palette.accent, std::max(hot * 0.5f, selected))), text);
    return clicked;
#else

    // Source-style section tab: bare text with a single underline. Keeping the hit box slightly wider than the ink
    // makes the short labels comfortable without reintroducing the old pill backgrounds.
    const auto* text = render::localization::tr(label);
    const auto text_size = ImGui::CalcTextSize(text);
    const auto size = ImVec2{text_size.x + 24.0f, 28.0f};
    ImGui::InvisibleButton(label, size);
    const auto clicked = ImGui::IsItemClicked();
    const auto hovered = ImGui::IsItemHovered();
    pointer_cursor_if_hovered();
    const auto id = ImGui::GetItemID();
    const auto hover_t = animate_state(g_hover_animations, id, hovered, 0.12f);
    const auto active_t = animate_selection(id, active);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddText({min.x + 12.0f, min.y + (size.y - text_size.y) * 0.5f},
                  packed(mix(k_text_muted, k_text_main, std::max(hover_t, active_t))), text);
    if (active_t > 0.01f)
    {
        draw->AddLine({min.x + 10.0f, max.y - 2.0f}, {max.x - 10.0f, max.y - 2.0f},
                      packed(mix(k_text_muted, k_text_main, active_t)), 1.5f);
    }
    return clicked;
#endif
}

ImVec2 svg_point(ImVec2 center, float x, float y)
{
    constexpr auto scale = 0.78f;
    return {center.x + (x - 12.0f) * scale, center.y + (y - 12.0f) * scale};
}

void svg_segment(ImDrawList* draw, ImVec2 from, ImVec2 to, ImU32 color, float thickness)
{
    draw->AddLine(from, to, color, thickness);
    const auto cap_radius = thickness * 0.5f;
    draw->AddCircleFilled(from, cap_radius, color, 12);
    draw->AddCircleFilled(to, cap_radius, color, 12);
}

void svg_polyline(ImDrawList* draw, std::span<const ImVec2> points, ImU32 color, bool closed, float thickness)
{
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        svg_segment(draw, points[i - 1], points[i], color, thickness);
    }
    if (closed && points.size() > 2)
        svg_segment(draw, points.back(), points.front(), color, thickness);
}

void draw_nav_icon(ImDrawList* draw, int icon, ImVec2 center, ImU32 color)
{
    if (icon == 0)
    {
        draw->AddCircle(center, 6.2f, color, 32, 1.65f);
        svg_segment(draw, svg_point(center, 12, 1.5f), svg_point(center, 12, 4.0f), color);
        svg_segment(draw, svg_point(center, 12, 20.0f), svg_point(center, 12, 22.5f), color);
        svg_segment(draw, svg_point(center, 1.5f, 12), svg_point(center, 4.0f, 12), color);
        svg_segment(draw, svg_point(center, 20.0f, 12), svg_point(center, 22.5f, 12), color);
        draw->AddCircleFilled(center, 1.35f, color, 18);
    }
    else if (icon == 1)
    {
        const std::array points{svg_point(center, 13, 2),  svg_point(center, 4, 14), svg_point(center, 11, 14),
                                svg_point(center, 10, 22), svg_point(center, 20, 9), svg_point(center, 13, 9)};
        svg_polyline(draw, points, color, true, 1.75f);
    }
    else if (icon == 2)
    {
        draw->PathClear();
        draw->PathLineTo(svg_point(center, 2, 12));
        draw->PathBezierCubicCurveTo(svg_point(center, 5.0f, 7.0f), svg_point(center, 8.0f, 5.0f),
                                     svg_point(center, 12, 5.0f), 12);
        draw->PathBezierCubicCurveTo(svg_point(center, 16.0f, 5.0f), svg_point(center, 19.0f, 7.0f),
                                     svg_point(center, 22, 12), 12);
        draw->PathBezierCubicCurveTo(svg_point(center, 19.0f, 17.0f), svg_point(center, 16.0f, 19.0f),
                                     svg_point(center, 12, 19.0f), 12);
        draw->PathBezierCubicCurveTo(svg_point(center, 8.0f, 19.0f), svg_point(center, 5.0f, 17.0f),
                                     svg_point(center, 2, 12), 12);
        draw->PathStroke(color, ImDrawFlags_Closed, 1.65f);
        draw->AddCircle(center, 3.1f, color, 24, 1.65f);
    }
    else if (icon == 3)
    {
        // Walk Bot: a walking figure, one arm and one leg forward.
        draw->AddCircle(svg_point(center, 13.0f, 4.0f), 2.0f, color, 20, 1.65f);
        svg_segment(draw, svg_point(center, 12.6f, 6.2f), svg_point(center, 10.8f, 13.2f), color);
        svg_segment(draw, svg_point(center, 11.8f, 8.2f), svg_point(center, 16.4f, 11.0f), color);
        svg_segment(draw, svg_point(center, 11.8f, 8.2f), svg_point(center, 6.8f, 10.6f), color);
        svg_segment(draw, svg_point(center, 10.8f, 13.2f), svg_point(center, 15.2f, 20.6f), color);
        svg_segment(draw, svg_point(center, 10.8f, 13.2f), svg_point(center, 6.0f, 20.2f), color);
    }
    else if (icon == 6)
    {
        // Automation: a gear.
        draw->AddCircle(center, 5.8f, color, 24, 1.6f);
        draw->AddCircle(center, 2.2f, color, 16, 1.5f);
        for (int i = 0; i < 8; ++i)
        {
            const auto angle = static_cast<float>(i) * 0.7853981634f;
            const auto c = std::cos(angle);
            const auto s = std::sin(angle);
            svg_segment(draw, {center.x + c * 5.2f, center.y + s * 5.2f},
                        {center.x + c * 8.4f, center.y + s * 8.4f}, color, 1.6f);
        }
    }
    else if (icon == 5)
    {
        // Configs: three sliders.
        for (int i = 0; i < 3; ++i)
        {
            const auto y = 5.0f + static_cast<float>(i) * 7.0f;
            svg_segment(draw, svg_point(center, 4.0f, y), svg_point(center, 20.0f, y), color, 1.5f);
            const auto knob_x = i == 0 ? 15.0f : i == 1 ? 8.0f : 13.0f;
            draw->AddCircleFilled(svg_point(center, knob_x, y), 2.4f, color, 16);
            draw->AddCircle(svg_point(center, knob_x, y), 2.4f, IM_COL32(0, 0, 0, 90), 16, 1.0f);
        }
    }
    else
    {
        constexpr std::array<ImVec2, 4> cells{ImVec2{4.0f, 4.0f}, ImVec2{13.0f, 4.0f}, ImVec2{4.0f, 13.0f},
                                              ImVec2{13.0f, 13.0f}};
        for (const auto& cell : cells)
        {
            draw->AddRect(svg_point(center, cell.x, cell.y), svg_point(center, cell.x + 7.0f, cell.y + 7.0f), color,
                          1.8f, 0, 1.65f);
        }
    }
}

bool nav_button(const char* label, bool active, int icon, const float width, const float alpha)
{
    ImGui::InvisibleButton(label, {width, 48.0f});
    const auto clicked = ImGui::IsItemClicked();
    const auto hovered = ImGui::IsItemHovered();
    pointer_cursor_if_hovered();
    const auto id = ImGui::GetItemID();
    const auto hover_t = animate_state(g_hover_animations, id, hovered);
    const auto active_t = animate_selection(id, active);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
#if defined(VESTA_ASTRAL_MENU)
    constexpr auto rounding = 4.0f;
#else
    constexpr auto rounding = 14.0f;
#endif
    if (active_t > 0.01f)
        soft_shadow(draw, min, max, rounding, {0.0f, 5.0f}, 10.0f, {k_accent.x, k_accent.y, k_accent.z, 1.0f},
                    active_t * 0.70f * alpha);
    const auto idle = ImVec4{k_bg_hover.x, k_bg_hover.y, k_bg_hover.z, k_bg_hover.w * hover_t};
    auto background = mix(idle, k_accent, active_t);
    background.w *= alpha;
    draw->AddRectFilled(min, max, packed(background), rounding);
    auto ink = mix(k_text_muted, ImVec4{1, 1, 1, 1}, std::max(hover_t, active_t));
    ink.w *= alpha;
    const auto color = packed(ink);
    draw_nav_icon(draw, icon, {min.x + 27.0f, min.y + 24.0f}, color);
    draw->AddText({min.x + 50.0f, min.y + (48.0f - ImGui::GetTextLineHeight()) * 0.5f}, color,
                  render::localization::tr(label));
    return clicked;
}

void begin_cards(const char* id)
{
    ImGui::PushID(id);
    g_cards_origin = ImGui::GetCursorScreenPos();
#if defined(VESTA_ASTRAL_MENU)
    g_cards_width = (ImGui::GetContentRegionAvail().x - 12.0f) * 0.5f;
#else
    g_cards_width = (ImGui::GetContentRegionAvail().x - 16.0f) * 0.5f;
#endif
    g_cards_y[0] = g_cards_y[1] = 0.0f;
    g_cards_index = 0;
}

void end_cards()
{
    const auto content_height = std::max(g_cards_y[0], g_cards_y[1]);
    ImGui::SetCursorScreenPos(g_cards_origin);
#if defined(VESTA_ASTRAL_MENU)
    ImGui::Dummy({g_cards_width * 2.0f + 12.0f, std::max(0.0f, content_height - 12.0f)});
#else
    ImGui::Dummy({g_cards_width * 2.0f + 16.0f, std::max(0.0f, content_height - 14.0f)});
#endif
    ImGui::PopID();
}
} // namespace ui::menu::detail
