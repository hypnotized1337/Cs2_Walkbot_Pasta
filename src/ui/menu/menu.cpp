#include <stdafx.hpp>
#include <render/presentation.hpp>
#include <ui/presentation.hpp>
#include <platform/windows/input.hpp>
#include <config/first_run.hpp>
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

namespace ui
{
using namespace ui::menu::detail;

bool menu_t::initialize(HWND hwnd)
{
    m_hwnd = hwnd;
    return true;
}

void menu_t::map_pointer_to_layout(float& x, float& y, const float display_width,
                                   const float display_height) const noexcept
{
    if (!is_open())
        return;
    const auto scale = current_menu_scale(display_width, display_height);
    if (std::abs(scale - 1.0f) < 0.0001f)
        return;
    const auto origin = menu_transform_origin(display_width, display_height);
    x = origin.x + (x - origin.x) / scale;
    y = origin.y + (y - origin.y) / scale;
}

void menu_t::map_pointer_to_screen(float& x, float& y, const float display_width,
                                   const float display_height) const noexcept
{
    if (!is_open())
        return;
    const auto scale = current_menu_scale(display_width, display_height);
    if (std::abs(scale - 1.0f) < 0.0001f)
        return;
    const auto origin = menu_transform_origin(display_width, display_height);
    x = origin.x + (x - origin.x) * scale;
    y = origin.y + (y - origin.y) * scale;
}

bool menu_t::menu_bounds(ImVec2& min, ImVec2& max) const noexcept
{
    // Keyed on the shell, not on is_open(): the first-run guide is a window of its own and must not inherit the
    // bounds of a menu that closed earlier. Nothing is drawn on the first frame of an open either, so the caller
    // keeps the pointer on the game side for that one frame.
    if (!m_open.load(std::memory_order_acquire))
        return false;
    min = g_menu_min;
    max = g_menu_max;
    return max.x > min.x && max.y > min.y;
}

void menu_t::reset_content_animation()
{
    m_content_animation = 0.0f;
    // Not exactly zero: the reset happens on the same frame the new page submits its vertices, and a literal zero would
    // spend that whole frame fully transparent, which reads as a blink on a 60 Hz display rather than as a pop.
    m_page_pop = 0.06f;
    m_pop_children_only = false;
}

void menu_t::reset_subtab_animation()
{
    m_content_animation = 0.0f;
    m_page_pop = 0.06f;
    m_pop_children_only = true;
}

void menu_t::poll_hotkey()
{
    // A fresh installation shows the guide by itself, without the menu; it waits for the movement keys like a normal open.
    const bool guide_wanted = config::first_run::pending();
    if (!guide_wanted)
        m_guide_open_pending = false;
    else if (!m_guide_visible.load(std::memory_order_relaxed) && !m_open.load(std::memory_order_relaxed))
        m_guide_open_pending = true;

    const auto menu_key = config::lifecycle_keys().menu;
    const bool hotkey_is_down = (::GetAsyncKeyState(menu_key) & 0x8000) != 0;
    // While the guide is up it is modal: the menu key waits until the guide is finished.
    const bool guide_modal = guide_wanted && m_guide_visible.load(std::memory_order_relaxed);
    if (hotkey_is_down && !m_menu_hotkey_was_down && !guide_modal)
    {
        if (m_open.load(std::memory_order_relaxed))
        {
            m_open.store(false, std::memory_order_release);
            m_index_warmed = false;
            m_index_probe_page = 0;
            m_index_probe_subtab = 0;
            // A finder left open when the menu closes must not keep the index recording every frame.
            close_finder();
            m_open_pending = false;
        }
        else
            m_open_pending = !m_open_pending;
    }
    m_menu_hotkey_was_down = hotkey_is_down;

    const bool open_menu = m_open_pending && !m_open.load(std::memory_order_relaxed);
    if (!open_menu && !m_guide_open_pending)
        return;

    std::vector<std::uint16_t> movement_keys{};
    constexpr std::array movement_actions{
        game::input_action::forward,
        game::input_action::back,
        game::input_action::left,
        game::input_action::right,
    };
    for (const auto action : movement_actions)
    {
        for (const auto& binding : game::input_bindings().candidates(action))
        {
            if (binding.device == game::input_device::keyboard && binding.virtual_key &&
                std::ranges::find(movement_keys, binding.virtual_key) == movement_keys.end())
            {
                movement_keys.push_back(binding.virtual_key);
            }
        }
    }
    if (std::ranges::any_of(movement_keys, [](const std::uint16_t key)
                            { return platform::windows::bound_input().physical_key_down(key); }))
    {
        return;
    }

    if (open_menu)
        m_open.store(true, std::memory_order_release);
    if (m_guide_open_pending)
    {
        m_guide_front_pending = true;
        m_guide_open_pending = false;
        m_guide_visible.store(true, std::memory_order_release);
    }
    std::vector<platform::windows::input_gateway::key_transition> releases{};
    releases.reserve(movement_keys.size());
    for (const auto key : movement_keys)
        releases.push_back({key, false});
    for (std::size_t offset = 0; offset < releases.size(); offset += 8)
        platform::windows::bound_input().keys(
            std::span{releases}.subspan(offset, std::min<std::size_t>(8, releases.size() - offset)));
    platform::windows::bound_input().clear_movement_gates();
    m_open_pending = false;
    g_toggle_animations.clear();
    reset_content_animation();
}

void menu_t::draw()
{
    // "Show the guide again" from the open menu: nothing to wait for.
    if (config::first_run::pending() && m_open.load(std::memory_order_acquire) &&
        !m_guide_visible.load(std::memory_order_acquire))
    {
        m_guide_front_pending = true;
        m_guide_visible.store(true, std::memory_order_release);
    }
    const bool menu_open = m_open.load(std::memory_order_acquire);
    const bool guide_visible = m_guide_visible.load(std::memory_order_acquire);
    if (!menu_open && !guide_visible)
    {
        return;
    }
    synchronize_menu_palette();

    const auto display = ImGui::GetIO().DisplaySize;
    const auto menu_scale = current_menu_scale(display.x, display.y);
    const auto transform_origin = menu_transform_origin(display.x, display.y);
    const menu_render_scope render_scope{display, transform_origin, menu_scale};
    const astral_style_scope style_scope;
    if (menu_open)
    {
        draw_astral(display.x, display.y);
        push_menu_font(render::fonts().menu_regular_12);
        draw_visual_editor();
        ImGui::PopFont();
    }

    if (guide_visible)
    {
        push_menu_font(render::fonts().menu_regular_12);
        draw_guide();
        ImGui::PopFont();
    }
    scale_menu_draw_lists(transform_origin, menu_scale);
}

void menu_t::index_pages()
{
    // The pages are drawn here from a child parked far outside the menu so their rows record themselves without
    // anything reaching the screen. Every row helper stops at its own label under the probe scope, so this pass cannot
    // read or write a setting, play an animation, open a popup, send input or change the tab. Each page runs once per
    // subtab, because a page only draws the tab that is selected. It runs once per menu open; a closed menu costs
    // nothing.
    const auto saved_cursor = ImGui::GetCursorScreenPos();
    const auto saved_weapon = m_weapon_group;
    const auto saved_visual = m_visual_group;
    const auto saved_misc = m_misc_group;
    const auto subtab_count = [](const int page) {
        switch (page)
        {
        case 0:
        case 1: return k_weapon_group_count;
        case 2: return k_visual_group_count;
        case 5: return k_misc_group_count;
        default: return 1;
        }
    };
    const auto set_subtab = [this](const int page, const int group) {
        switch (page)
        {
        case 0:
        case 1: m_weapon_group = group - 1; break;
        case 2: m_visual_group = group; break;
        case 5: m_misc_group = group; break;
        default: break;
        }
    };
    // One tab per frame. The whole pass used to run on the frame the menu opened, and its cost showed as a hitch;
    // a timer budget would instead leave the finder answering from a half-built index. A unit is one page with one
    // tab selected, which is a fraction of drawing that page for real, and the tabs are done a dozen frames in.
    while (m_index_probe_page < k_page_count && m_index_probe_subtab >= subtab_count(m_index_probe_page))
    {
        ++m_index_probe_page;
        m_index_probe_subtab = 0;
    }
    if (m_index_probe_page >= k_page_count)
    {
        m_index_warmed = true;
        ImGui::SetCursorScreenPos(saved_cursor);
        m_weapon_group = saved_weapon;
        m_visual_group = saved_visual;
        m_misc_group = saved_misc;
        return;
    }
    const auto page = m_index_probe_page;
    const auto subtab = m_index_probe_subtab;
    [[maybe_unused]] const control_index::probe_scope probe{};
    ImGui::SetCursorScreenPos({-100000.0f, -100000.0f});
    ImGui::BeginChild("##control_index_probe", {772.0f, 900.0f}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    set_subtab(page, subtab);
    ImGui::PushID(4096 + page * 32 + subtab);
    control_index::begin_page(k_page_names[page], page_subtab(page, m_weapon_group, m_visual_group, m_misc_group));
    {
        push_menu_font(render::fonts().menu_source_18);
        switch (page)
        {
        case 0: draw_aimbot(); break;
        case 1: draw_triggerbot(); break;
        case 2: draw_visuals(); break;
        case 3: draw_walk_bot(); break;
        case 4: draw_automation(); break;
        case 5: draw_misc(); break;
        default: draw_configs(); break;
        }
        ImGui::PopFont();
    }
    control_index::end_page();
    ImGui::PopID();
    ImGui::EndChild();
    ++m_index_probe_subtab;
    if (m_index_probe_page >= k_page_count - 1 && m_index_probe_subtab >= subtab_count(m_index_probe_page))
        m_index_warmed = true;
    ImGui::SetCursorScreenPos(saved_cursor);
    // The pass must not leave a different tab selected than the one the player is looking at.
    m_weapon_group = saved_weapon;
    m_visual_group = saved_visual;
    m_misc_group = saved_misc;
}
} // namespace ui
