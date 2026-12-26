#pragma once

#include <string>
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
// Replaces the Windows account name in the menu footer. Only the screenshot tool sets it, so no real name is published.
inline const char* g_menu_user_name_override = nullptr;
// The name in the menu footer and the watermark, and its first letter for when there is no picture.
[[nodiscard]] const char* user_display_name();
[[nodiscard]] std::string user_initial();

class menu_t
{
public:
    bool initialize(HWND hwnd);
    void poll_hotkey();
    void draw();
    void map_pointer_to_layout(float& x, float& y, float display_width, float display_height) const noexcept;
    void map_pointer_to_screen(float& x, float& y, float display_width, float display_height) const noexcept;
    // The shell's rectangle in layout coordinates. The overlay turns it into a screen rect so the pointer belongs to
    // the menu over the menu and to the desktop everywhere else.
    [[nodiscard]] bool menu_bounds(ImVec2& min, ImVec2& max) const noexcept;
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
        m_finder_scroll = 0.0f;
    }
    [[nodiscard]] bool is_open() const noexcept
    {
        // The first-run guide is a window of its own and takes input like the menu does.
        return m_open.load(std::memory_order_acquire) || m_guide_visible.load(std::memory_order_acquire);
    }

private:
    friend struct menu_render_test_access;
    void draw_astral(float display_width, float display_height);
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
    // Sub-tab switches animate the content under the strip, never the strip itself.
    void reset_subtab_animation();
    void index_pages();
    void draw_finder_field();
    void draw_finder(float display_width, float display_height);
    void open_finder();
    void close_finder();
    void jump_to(const control_index::entry& item);

    std::atomic<bool> m_open{};
    bool m_menu_hotkey_was_down{};
    bool m_open_pending{};
    HWND m_hwnd{};
    int m_page{};
    int m_weapon_group{-1};
    int m_visual_group{};
    int m_misc_group{};
    bool m_index_warmed{};
    // The tab the background index pass is on; it walks one tab per frame while the menu is open.
    int m_index_probe_page{};
    int m_index_probe_subtab{};
    // The footer field's open amount, 0 collapsed to 1 settled; the plate widens out of the glyph on it.
    float m_finder_field_anim{};
    // Pixels the result slot is scrolled down. The slot is drawn in the page window, so it owns its offset.
    float m_finder_scroll{};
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
    bool m_finder_focus_pending{};
    // Ctrl+F pressed again while the finder is up: the field takes the keyboard and its text is selected, so the next
    // keystroke replaces the query instead of appending to it.
    bool m_finder_select_all{};
    char m_finder_query[64]{};
    int m_finder_selection{};
    float m_content_animation{1.0f};
    // Shell page pop: 0 right after a page switch, eased to 1 over ~0.24 s. `children_only` leaves the page's own
    // drawing (the sub-tab strip) still and animates just the content children.
    float m_page_pop{1.0f};
    bool m_pop_children_only{};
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
