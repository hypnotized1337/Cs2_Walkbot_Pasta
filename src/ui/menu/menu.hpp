#pragma once

#include <windows.h>

#include <imgui.h>

#include <atomic>
#include <string_view>

namespace ui::control_index
{
struct entry;
}

namespace ui
{
class menu_t
{
public:
    bool initialize(HWND hwnd);
    void poll_hotkey();
    void draw();
    void map_pointer_to_layout(float& x, float& y, float display_width, float display_height) const noexcept;
    void map_pointer_to_screen(float& x, float& y, float display_width, float display_height) const noexcept;
    void close() noexcept
    {
        m_open.store(false, std::memory_order_release);
        m_index_warmed = false;
        m_finder_open = false;
    }
    [[nodiscard]] bool is_open() const noexcept
    {
        // The first-run guide is a window of its own and takes input like the menu does.
        return m_open.load(std::memory_order_acquire) || m_guide_visible.load(std::memory_order_acquire);
    }

private:
    friend struct menu_render_test_access;
#if defined(VESTA_ASTRAL_MENU)
    void draw_astral(float display_width, float display_height);
    void draw_astral_automation();
#endif
    void draw_top_bar();
    void draw_content();
    void draw_guide();
    void draw_visual_editor();
    void begin_combat_page(bool triggerbot);
    void end_combat_page();
    void draw_aimbot();
    void draw_triggerbot();
    void draw_automation();
    void draw_visuals();
    void draw_walk_bot();
    void draw_misc();
    void draw_configs();
    void reset_content_animation();
    void index_pages();
    void draw_finder(float display_width, float display_height);
    void open_finder();
    void jump_to(const control_index::entry& item);

    std::atomic<bool> m_open{};
    bool m_menu_hotkey_was_down{};
    bool m_open_pending{};
    HWND m_hwnd{};
#if defined(VESTA_ASTRAL_MENU)
    int m_page{4};
#else
    int m_page{};
#endif
    int m_weapon_group{-1};
    int m_visual_group{};
    int m_misc_group{};
    bool m_index_warmed{};
    bool m_finder_open{};
    // Frames spent waiting for a jumped-to row to draw; negative when no jump is pending. The footer notice shows for
    // a moment when the row never came.
    int m_reveal_frames{-1};
    double m_notice_until{};
    bool m_finder_focus_pending{};
    char m_finder_query[64]{};
    int m_finder_selection{};
    float m_content_animation{1.0f};
    float m_visual_editor_animation{};
    bool m_preview_orbiting{};
    int m_guide_step{};
    const char* m_guide_message{};       // English key of a fixed message; translated when drawn
    std::atomic<bool> m_guide_visible{}; // the guide window is on screen, including its fade-out
    bool m_guide_open_pending{};         // the guide waits for the movement keys to be released
    bool m_guide_front_pending{};        // raise the guide above the menu on its first frame
    float m_guide_anim{};                // 0 hidden .. 1 fully shown
    float m_guide_step_anim{1.0f};       // 1 once the content of the current step has settled
    int m_guide_shown_step{};
    int m_guide_direction{1};
    float m_guide_dot[4]{1.0f, 0.0f, 0.0f, 0.0f};
    float m_guide_hover[2]{};
};
} // namespace ui
