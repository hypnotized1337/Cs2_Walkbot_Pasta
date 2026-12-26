#include <stdafx.hpp>

// Presentation adapted from Astral-Remake by kdt255; see third_party/astral/LICENSE.
#include <ui/menu/menu.hpp>
#include <ui/menu/internal.hpp>
#include <ui/overlay/overlay.hpp>
#include <ui/presentation.hpp>
#include <ui/astral/icons.hpp>
#include <config/settings.hpp>
#include <ui/astral/draw.hpp>
#include <ui/astral/widgets.hpp>
#include <render/fonts.hpp>
#include <render/presentation.hpp>
#include <render/text/localization.hpp>

namespace ui
{
using namespace ui::menu::detail;

namespace
{
constexpr float k_header_height = 50.0f;
constexpr float k_footer_height = 32.0f;

// Menu chrome identity. The footer name is the Windows account name; the header reuses the product name so the two can
// never drift apart.
constexpr const char* k_menu_product_name = "PASTA";

// Windows account names can be long; the footer also has to fit the hint and the search glyph.
constexpr std::size_t k_menu_user_name_limit = 24;

// The name of the signed-in Windows account, read once and only ever drawn.
[[nodiscard]] const char* menu_user_name()
{
    if (g_menu_user_name_override != nullptr)
        return g_menu_user_name_override;
    static const std::string name = []() -> std::string
    {
        std::array<wchar_t, 257> buffer{}; // UNLEN + 1
        auto length = static_cast<DWORD>(buffer.size());
        if (!::GetUserNameW(buffer.data(), &length) || length <= 1)
            return "Player";
        std::wstring wide(buffer.data(), length - 1);
        if (wide.size() > k_menu_user_name_limit)
        {
            wide.resize(k_menu_user_name_limit);
            // Never leave half of a surrogate pair behind.
            if (IS_HIGH_SURROGATE(wide.back()))
                wide.pop_back();
            wide += L"...";
        }
        const auto size =
            ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(std::max(size, 0)), '\0');
        if (size <= 0 || ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(),
                                               size, nullptr, nullptr) != size)
            return "Player";
        return text;
    }();
    return name.c_str();
}

// The first letter of the name, in upper case, for accounts without a picture.
[[nodiscard]] std::string menu_user_initial(const char* name)
{
    std::array<wchar_t, 8> wide{};
    const auto length = std::min<int>(static_cast<int>(std::strlen(name)), 4);
    int bytes = 1;
    while (bytes < length && (static_cast<unsigned char>(name[bytes]) & 0xC0) == 0x80)
        ++bytes;
    const auto count = ::MultiByteToWideChar(CP_UTF8, 0, name, bytes, wide.data(), static_cast<int>(wide.size()));
    ::CharUpperBuffW(wide.data(), static_cast<DWORD>(std::max(count, 0)));
    std::string result(8, '\0');
    result.resize(static_cast<std::size_t>(std::max(
        ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, result.data(), 8, nullptr, nullptr), 0)));
    return result;
}

// Footer strip geometry in logical design pixels.
constexpr float k_footer_inset = 12.0f;
constexpr float k_footer_avatar_radius = 10.0f;
constexpr float k_footer_label_gap = 8.0f;

// Stars replace the old pasta field: the header reads as a strip of night sky, so the decoration is a slow drift of
// four-point sparkles over the accent gradient, thinning out at both edges and twinkling out of phase.
[[nodiscard]] float star_hash(const int index, const int salt)
{
    const auto value = std::sin(static_cast<float>(index) * 127.1f + static_cast<float>(salt) * 311.7f) * 43758.5453f;
    return value - std::floor(value);
}

void sparkle(ImDrawList& draw, const ImVec2 center, const float radius, const ImU32 color)
{
    // Two thin diamonds crossing at the centre: crisp at header size, where a filled star polygon would smear into a
    // blob, and the overlap gives the core its extra brightness for free.
    const auto waist = std::max(0.65f, radius * 0.19f);
    const ImVec2 vertical[]{ImVec2{center.x, center.y - radius}, ImVec2{center.x + waist, center.y},
                            ImVec2{center.x, center.y + radius}, ImVec2{center.x - waist, center.y}};
    const ImVec2 horizontal[]{ImVec2{center.x, center.y - waist}, ImVec2{center.x + radius, center.y},
                              ImVec2{center.x, center.y + waist}, ImVec2{center.x - radius, center.y}};
    draw.AddConvexPolyFilled(vertical, 4, color);
    draw.AddConvexPolyFilled(horizontal, 4, color);
}

// `quiet` is where the title text ends and `tabs` where the glyphs begin: the stars live only between
// the two, so none of them reads as a stray mark on a letter or an icon.
void header_decoration(ImDrawList& draw, const ImVec2 origin, const ImVec2 size, const float quiet, const float tabs)
{
    const auto time = static_cast<float>(ImGui::GetTime());
    draw.PushClipRect(origin, origin + size, true);
    // Three size layers: dust, small stars and the few big sparkles the reference puts between them. Every value is a
    // hash of the index, so the field is the same every launch and never clumps or flickers between frames.
    constexpr int k_star_count = 48;
    for (int i = 0; i < k_star_count; ++i)
    {
        const auto layer = i % 3;
        const auto radius = layer == 0 ? 0.9f + star_hash(i, 3) * 0.8f
                          : layer == 1 ? 1.8f + star_hash(i, 3) * 1.2f
                                       : 2.9f + star_hash(i, 3) * 2.1f;
        const auto speed = 2.4f + static_cast<float>(layer) * 2.2f + star_hash(i, 4) * 2.6f;
        const auto x = std::fmod(star_hash(i, 1) * size.x + time * speed, size.x);
        const auto y = 2.0f + star_hash(i, 2) * (size.y - 6.0f) +
                       std::sin(time * 0.45f + star_hash(i, 5) * 6.2831853f) * 1.2f;
        const auto twinkle = 0.60f + 0.40f * std::sin(time * 1.35f + star_hash(i, 6) * 6.2831853f);
        // Fade at both edges so the wrap back to the left never pops.
        const auto edge = std::clamp(std::min(x, size.x - x) / 16.0f, 0.0f, 1.0f);
        const auto alpha = (layer == 0 ? 84.0f : layer == 1 ? 112.0f : 136.0f) * twinkle * edge *
                           std::clamp((x - quiet) / 24.0f, 0.0f, 1.0f) *
                           std::clamp((tabs - x) / 40.0f, 0.0f, 1.0f);
        if (alpha < 12.0f)
            continue;
        const auto center = origin + ImVec2{x, y};
        if (radius > 2.6f)
            draw.AddCircleFilled(center, radius * 0.62f, IM_COL32(226, 220, 255, static_cast<int>(alpha * 0.22f)), 16);
        sparkle(draw, center, radius, IM_COL32(248, 245, 255, static_cast<int>(alpha)));
    }
    draw.PopClipRect();
}

} // namespace

void menu_t::draw_astral(float display_width, float display_height)
{
    astral::widgets::begin_frame();
    ImGui::SetNextWindowPos(initial_menu_layout_position(display_width, display_height), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({k_menu_width, k_menu_surface_height}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 3.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1, 1, 1, 1});
    // The shell draws every child at a hand-computed position, so it must never scroll: a focus reveal or a one-pixel
    // content overflow would slide the page out from under the chrome and then back again. Pages scroll in their own
    // child, which owns a themed scrollbar.
    ImGui::Begin("##vesta_astral_menu", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse);
    const auto min = ImGui::GetWindowPos();
    const auto max = min + ImVec2{k_menu_width, k_menu_surface_height};
    g_menu_min = min;
    g_menu_max = max;
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, packed(k_bg_base), 6.0f);
    const auto accent = k_accent;
    const auto saved_style = ImGui::GetStyle();
    astral::widgets::set_accent(accent, accent);
    ImGui::GetStyle() = saved_style;
    // Both ends are darkened: the title and tab glyphs are white, and the default accent is too pale to carry them.
    const auto shade = [&](const float amount) {
        return packed(ImVec4{accent.x * amount, accent.y * amount, accent.z * amount, 1.0f});
    };
    const auto vertex_start = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, {max.x, min.y + k_header_height}, IM_COL32_WHITE, 6.0f, ImDrawFlags_RoundCornersTop);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, vertex_start, draw->VtxBuffer.Size,
                                                 min, {max.x, min.y}, shade(0.56f), shade(0.30f));
    ImGui::PushFont(astral::widgets::get().fonts.bold, 17.5f);
    // Where the player is, in words: the tabs are glyphs only, and a finder jump can land on any page and subtab.
    {
        const auto& fonts = astral::widgets::get().fonts;
        auto place = std::string{render::localization::tr(k_page_names[m_page])};
        const auto subtab = page_subtab(m_page, m_weapon_group, m_visual_group, m_misc_group);
        if (!subtab.empty())
            place.append(" \xE2\x80\xBA ").append(render::localization::tr(subtab));
        const auto left = min.x + 17.0f + ImGui::CalcTextSize(k_menu_product_name).x + 14.0f;
        const auto text_end = left - min.x + astral::draw::text_width(fonts.regular, 14.0f, place.c_str());
        header_decoration(*draw, min, {k_menu_width, k_header_height}, text_end + 8.0f, 400.0f);
        draw->AddText(min + ImVec2{17, 17}, IM_COL32_WHITE, k_menu_product_name);
        draw->PushClipRect({left, min.y}, {min.x + 420.0f, min.y + k_header_height}, true);
        draw->AddText(fonts.regular, 14.0f, {left, min.y + 19.5f}, IM_COL32(255, 255, 255, 190), place.c_str());
        draw->PopClipRect();
    }
    ImGui::SetCursorPos({0, 0});
    ImGui::InvisibleButton("##header_drag", {420, k_header_height});
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        ImGui::SetWindowPos(initial_menu_layout_position(display_width, display_height));
    else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        // The header is the only handle, so a piece of it always stays on screen to drag the menu back by.
        constexpr auto k_grip = 120.0f;
        const auto* viewport = ImGui::GetMainViewport();
        const auto work_min = viewport->WorkPos;
        const auto work_max = viewport->WorkPos + viewport->WorkSize;
        const auto wanted = min + ImGui::GetIO().MouseDelta;
        ImGui::SetWindowPos({std::clamp(wanted.x, work_min.x - 420.0f + k_grip,
                                        std::max(work_min.x, work_max.x - k_grip)),
                             std::clamp(wanted.y, work_min.y, std::max(work_min.y, work_max.y - k_header_height))});
    }

    const auto select_page = [this](const int page) {
        if (m_page == page)
            return;
        m_page = page;
        reset_content_animation();
    };
    static constexpr astral::icon_id icons[]{astral::icon_id::mouse, astral::icon_id::crosshair, astral::icon_id::eye,
        astral::icon_id::person, astral::icon_id::lightning, astral::icon_id::gear, astral::icon_id::folder};
    // Feature pages wear a dot while something on them is working, so the state shows from any page. Automation has no
    // main switch: any of its features counts, and the two that need the walk bot only with it.
    const bool running[k_page_count]{config::combat_settings.global.aimbot_enabled,
                                     config::combat_settings.global.triggerbot_enabled,
                                     config::visual_settings.m_player.enabled,
                                     config::general_settings.m_walk_bot.enabled,
                                     config::general_settings.auto_accept ||
                                         (config::general_settings.m_walk_bot.enabled &&
                                          (config::general_settings.m_walk_bot.auto_rejoin ||
                                           config::general_settings.m_walk_bot.auto_disconnect))};
    for (int i = 0; i < k_page_count; ++i)
    {
        ImGui::PushID(i);
        const ImVec2 center{min.x + 446.0f + i * 52.0f, min.y + 25.0f};
        ImGui::SetCursorScreenPos(center - ImVec2{22, 20});
        if (ImGui::InvisibleButton(k_page_names[i], {44, 40}))
            select_page(i);
        const auto hover = ImGui::IsItemHovered();
        auto* storage = ImGui::GetStateStorage();
        const auto id = ImGui::GetID("selected");
        const auto target = m_page == i ? 1.0f : hover ? 0.80f : 0.52f;
        const auto blend = 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 14.0f);
        const auto selected = storage->GetFloat(id, target) + (target - storage->GetFloat(id, target)) * blend;
        storage->SetFloat(id, selected);
        // Thin line glyphs sit directly on the starfield, and at the old resting alpha they dissolved into it. A
        // one-pixel dark cast under the same mask re-establishes the silhouette without turning the bar into badges.
        const auto& atlas = astral::widgets::get().icons;
        const auto glyph = static_cast<int>(255.0f * selected);
        atlas.draw(draw, icons[i], center + ImVec2{0.0f, 1.0f}, IM_COL32(0, 0, 0, glyph * 55 / 100));
        atlas.draw(draw, icons[i], center, IM_COL32(255, 255, 255, glyph));
        // The mark under the selected tab grows out of its own animation instead of snapping on, so changing pages reads
        // as one motion with the content pop.
        const auto active_id = ImGui::GetID("active");
        const auto active_target = m_page == i ? 1.0f : 0.0f;
        const auto active_held = storage->GetFloat(active_id, active_target);
        const auto active = active_held + (active_target - active_held) * blend;
        storage->SetFloat(active_id, active);
        if (active > 0.01f)
        {
            const auto half = 10.0f * active;
            draw->AddLine(center + ImVec2{-half, 20}, center + ImVec2{half, 20},
                          IM_COL32(255, 255, 255, static_cast<int>(255.0f * active)), 2.0f);
        }
        const auto running_id = ImGui::GetID("running");
        const auto running_target = running[i] ? 1.0f : 0.0f;
        const auto running_held = storage->GetFloat(running_id, running_target);
        const auto lit = running_held + (running_target - running_held) * blend;
        storage->SetFloat(running_id, lit);
        if (lit > 0.01f)
        {
            // The dark rim keeps the dot apart from the glyph it overlaps.
            const auto dot = center + ImVec2{12.0f, -9.0f};
            draw->AddCircleFilled(dot, 4.2f * lit, shade(0.34f), 16);
            draw->AddCircleFilled(dot, 2.6f * lit, packed(accent), 16);
        }
        if (hover)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            // Below the header, so it never covers the other glyphs. The dot on the glyph already says "on".
            astral::widgets::glyph_hint(render::localization::tr(k_page_names[i]), std::format("Ctrl+{}", i + 1).c_str(),
                                        {center.x, min.y + k_header_height + 5.0f});
        }
        ImGui::PopID();
    }
    ImGui::PopFont();

    if (!m_index_warmed)
        index_pages();
    const auto& io = ImGui::GetIO();
    // The finder opens on Ctrl+F unless a text field already has the keyboard: typing in one must never be taken for
    // the shortcut. ImGui's WantTextInput is the menu's own text-entry flag. Pressed again while it is up, the field
    // takes the keyboard with its text selected, so typing replaces the query instead of appending to it.
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F, false))
    {
        if (m_finder_open)
        {
            m_finder_focus_pending = true;
            m_finder_select_all = true;
        }
        else if (!io.WantTextInput)
            open_finder();
    }

    // Page keys stay out of the way of anything that owns the keyboard: a text field, the finder, or a bind waiting for
    // its key, which must receive the digit instead of losing it to a page switch.
    if (io.KeyCtrl && !io.KeyAlt && !io.WantTextInput && !m_finder_open && g_listening_key == nullptr)
    {
        for (int i = 0; i < k_page_count; ++i)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + i), false))
                select_page(i);
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
            select_page((m_page + (io.KeyShift ? k_page_count - 1 : 1)) % k_page_count);
    }

    g_footer_hint = nullptr;
    const auto content_height = k_menu_surface_height - k_header_height - k_footer_height;
    // Capped at one 60 Hz frame. A page switch is exactly when the first frame of a heavy page (Aimbot, Triggerbot) runs
    // long, and letting that one frame advance a fifth of the animation made the pop jump on those pages while the light
    // ones glided; the clock now advances by the same small step everywhere.
    m_page_pop = std::min(1.0f, m_page_pop + std::min(io.DeltaTime, 1.0f / 60.0f) / 0.26f);
    ImGui::SetCursorPos({0, k_header_height});
    ImGui::BeginChild("##astral_content", {k_menu_width, content_height}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    auto* const page_window = ImGui::GetCurrentWindow();
    auto* content_draw = ImGui::GetWindowDrawList();
    const auto content_vtx_from = content_draw->VtxBuffer.Size;
    ImGui::PushID(m_page);
    control_index::begin_page(k_page_names[m_page], page_subtab(m_page, m_weapon_group, m_visual_group, m_misc_group));
    {
        // Layout stays in place while shared helpers use the Astral presentation.
        push_menu_font(render::fonts().menu_source_18);
        switch (m_page)
        {
        case 0: draw_aimbot(); break;
        case 1: draw_triggerbot(); break;
        case 2: draw_visuals(); break;
        case 3: draw_walk_bot(); break;
        case 4: draw_automation(); break;
        case 5: draw_misc(); break;
        case 6: draw_configs(); break;
        }
        ImGui::PopFont();
    }
    control_index::end_page();
    ImGui::PopID();
    // The result slot is drawn inside the page container: it is clipped to it, shares the shell's transform, and
    // physically cannot be placed over the footer or outside the menu.
    draw_finder(display_width, display_height);
    ImGui::EndChild();

    // Page pop: the first frames after a switch are scaled and faded in place, with no layout work. Every page draws its
    // cards into child windows, and each child owns its own draw list, so the page's list alone is not the page: the
    // children have to be transformed too, or only the sub-tab strip (which the page draws itself) would animate. On a
    // sub-tab switch the page's own list is deliberately left alone: that is what keeps the strip still while the
    // content under it pops. The scale only grows toward 1 because the clip rect is not transformed.
    if (m_page_pop < 1.0f)
    {
        const auto t = std::clamp(m_page_pop, 0.0f, 1.0f);
        const auto eased = 1.0f - std::pow(1.0f - t, 5.0f);
        const auto scale = 0.960f + 0.040f * eased;
        const ImVec2 pivot{min.x + k_menu_width * 0.5f, min.y + k_header_height + content_height * 0.5f};
        const auto fade_alpha = static_cast<unsigned int>(std::clamp(eased, 0.0f, 1.0f) * 255.0f + 0.5f);
        std::vector<ImDrawList*> transformed{};
        const auto pop_list = [&](ImDrawList* list, const int from) {
            if (list == nullptr || std::find(transformed.begin(), transformed.end(), list) != transformed.end())
                return;
            transformed.push_back(list);
            for (int vertex = from; vertex < list->VtxBuffer.Size; ++vertex)
            {
                auto& v = list->VtxBuffer[vertex];
                v.pos.x = pivot.x + (v.pos.x - pivot.x) * scale;
                v.pos.y = pivot.y + (v.pos.y - pivot.y) * scale;
                const auto alpha = (v.col >> IM_COL32_A_SHIFT) & 0xFF;
                v.col = (v.col & ~IM_COL32_A_MASK) | ((alpha * fade_alpha / 255u) << IM_COL32_A_SHIFT);
            }
        };
        if (!m_pop_children_only)
            pop_list(content_draw, content_vtx_from);
        const auto pop_children = [&](auto&& self, const ImGuiWindow* window) -> void {
            for (auto* child : window->DC.ChildWindows)
            {
                if (child == nullptr || (child->Flags & ImGuiWindowFlags_Popup) != 0)
                    continue;
                pop_list(child->DrawList, 0);
                self(self, child);
            }
        };
        pop_children(pop_children, page_window);
    }

    // A jumped-to row reports itself on the frame after the page switches. If it never draws (a control behind a closed
    // popup, say) the armed id is dropped quietly: the jump already happened, so the footer never claims the control was
    // missing. A search either lands on the thing or it does not exist -- never a false "not visible".
    if (m_reveal_frames >= 0)
    {
        if (!control_index::pending_focus())
            m_reveal_frames = -1;
        else if (m_reveal_frames++ >= 2)
        {
            control_index::clear_focus();
            m_reveal_frames = -1;
        }
    }

    draw->AddLine({min.x + 12, max.y - k_footer_height}, {max.x - 12, max.y - k_footer_height}, packed(k_border_light));
    // Footer: who is signed in on the left, version and search on the right, and nothing between them until a control
    // has something to say. The search glyph comes from the icon atlas like the tab icons.
    const auto footer_center = max.y - k_footer_height * 0.5f;
    const auto& footer_fonts = astral::widgets::get().fonts;
    const auto* user_name = menu_user_name();
    const ImVec2 avatar{min.x + k_footer_inset + k_footer_avatar_radius, footer_center};
    const ImVec2 avatar_extent{k_footer_avatar_radius, k_footer_avatar_radius};
    if (auto* picture = bound_overlay().user_picture_texture(); picture != nullptr)
        draw->AddImageRounded(reinterpret_cast<ImTextureID>(picture), avatar - avatar_extent, avatar + avatar_extent,
                              {0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, k_footer_avatar_radius);
    else
    {
        draw->AddCircleFilled(avatar, k_footer_avatar_radius, shade(0.56f), 32);
        const auto initial = menu_user_initial(user_name);
        astral::draw::text_cap_centered(
            draw, footer_fonts.bold, 11.5f,
            avatar.x - astral::draw::text_width(footer_fonts.bold, 11.5f, initial.c_str()) * 0.5f, footer_center,
            IM_COL32_WHITE, initial.c_str());
    }
    const auto name_left = min.x + k_footer_inset + k_footer_avatar_radius * 2.0f + k_footer_label_gap;
    const auto name_origin = astral::draw::text_cap_centered(draw, footer_fonts.bold, 12.5f, name_left, footer_center,
                                                             IM_COL32_WHITE, user_name);
    const auto name_right = name_origin.x + astral::draw::text_width(footer_fonts.bold, 12.5f, user_name);
    // Search control: the finder's field grows out of this glyph and carries it along, so the bar has one widget in
    // that corner instead of a field floating in a popup over the menu.
    draw_finder_field();
    // The version keeps its distance from the search field, which grows to the left while it is open.
    constexpr const char* version = "v" VESTA_VERSION;
    const auto version_left =
        m_finder_icon_min.x - 12.0f - astral::draw::text_width(footer_fonts.regular, 12.0f, version);
    if (version_left > name_right + 18.0f)
        astral::draw::text_cap_centered(draw, footer_fonts.regular, 12.0f, version_left, footer_center,
                                        packed(k_text_muted), version);
    // How to use the control under the pointer.
    if (g_footer_hint != nullptr)
    {
        const auto* hint = render::localization::tr(g_footer_hint);
        const auto hint_left = std::max(name_right + 18.0f, version_left - 16.0f -
                                        astral::draw::text_width(footer_fonts.regular, 12.0f, hint));
        draw->PushClipRect({name_right + 18.0f, max.y - k_footer_height}, {version_left - 12.0f, max.y}, true);
        astral::draw::text_cap_centered(draw, footer_fonts.regular, 12.0f, hint_left, footer_center,
                                        packed(k_text_muted), hint);
        draw->PopClipRect();
    }

    ImGui::SetCursorPos({0, 0});
    ImGui::Dummy({0, 0});
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);

}

const char* user_display_name()
{
    return menu_user_name();
}

std::string user_initial()
{
    return menu_user_initial(menu_user_name());
}
} // namespace ui
