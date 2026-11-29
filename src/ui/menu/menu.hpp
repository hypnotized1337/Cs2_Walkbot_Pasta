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
        m_index_probe_page = 0;
        m_index_probe_subtab = 0;
        m_finder_open = false;
        // The field is part of the footer, so it leaves with the menu rather than fading out behind it: cleared here,
        // and its animation starts from collapsed the next time the menu opens.
        m_finder_query[0] = '\0';
        m_finder_field_anim = 0.0f;
        m_finder_anim = 0.0f;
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
    void draw_finder_field();
    void draw_finder(float display_width, float display_height);
    void open_finder();
    void close_finder();
    // Ctrl+Shift+F: writes every indexed row to finder_index.txt in the log folder, for reading the index from outside.
    void dump_index() const;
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
    // The tab the background index pass is on; it walks one tab per frame while the menu is open.
    int m_index_probe_page{};
    int m_index_probe_subtab{};
    // The finder's open animation, 0 just opened to 1 settled, in seconds of smoothed time.
    float m_finder_anim{};
    // The footer field's own open amount, 0 collapsed to 1 settled; the list above it rides the same state.
    float m_finder_field_anim{};
    // Height the list had on its last open frame, kept for the fade-out so closing does not resize the panel.
    float m_finder_height{};
    // Where the field and its glyph were drawn this frame: the list hangs from the one, and a click can be told from
    // the other without asking ImGui, since both live in the menu window and not in a window of their own.
    ImVec2 m_finder_field_min{};
    ImVec2 m_finder_field_max{};
    ImVec2 m_finder_icon_min{};
    ImVec2 m_finder_icon_max{};
    // When the query last took a keystroke; the caret's blink starts bright there and fades from it.
    double m_finder_typed_at{};
    bool m_finder_open{};
    // Frames spent waiting for a jumped-to row to draw; negative when no jump is pending. The footer notice shows for
    // a moment when the row never came.
    int m_reveal_frames{-1};
    double m_notice_until{};
    // Wording of the footer notice while m_notice_until is in the future; null keeps the default sentence.
    const char* m_notice_text{};
    bool m_finder_focus_pending{};
    // Ctrl+F pressed again while the finder is up: the field takes the keyboard and its text is selected, so the next
    // keystroke replaces the query instead of appending to it.
    bool m_finder_select_all{};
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
