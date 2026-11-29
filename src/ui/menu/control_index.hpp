#pragma once
#include <imgui.h>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The menu's own list of the rows it can draw. Rows record themselves as they are submitted, and a probe pass records
// the pages that have not been visited, so nothing here is written out by hand and a renamed row cannot leave a stale
// entry behind. Every row that is visible on the page while it draws is indexed, including greyed-out ones.
namespace ui::control_index
{
struct entry
{
    ImGuiID id{};
    std::string page;
    std::string subtab;
    std::string section;
    std::string label;
    // Recorded while a disabled scope is open (Walk Bot off, no config folder): the finder still lists the row, marked.
    bool locked{};
};

// Context, opened by the menu shell (page, subtab) and the card/panel helpers (section) around the rows they draw.
void begin_page(std::string_view page, std::string_view subtab);
void set_subtab(std::string_view subtab);
void end_page();
void push_section(std::string_view section);
void pop_section();
class section_scope
{
public:
    explicit section_scope(std::string_view section);
    ~section_scope();
    section_scope(const section_scope&) = delete;
    section_scope& operator=(const section_scope&) = delete;

private:
    bool pushed_ = false;
};

// Called from begin_row for every row; returns the row's stable id, or 0 when nothing is watching. `popups` is the open
// settings-popup chain; rows inside one are skipped, because opening a popup is not something the finder can do.
ImGuiID record_row(const char* label, std::span<const std::string_view> popups);

[[nodiscard]] std::span<const entry> entries();

// Recording is off unless a probe is running or the finder is open, so a closed finder costs one branch per row.
void set_recording(bool recording);
[[nodiscard]] bool sampling();

// The probe records rows without running their bodies: no setting, animation, popup, tab or scroll can change.
class probe_scope
{
public:
    probe_scope();
    ~probe_scope();
    probe_scope(const probe_scope&) = delete;
    probe_scope& operator=(const probe_scope&) = delete;
};
[[nodiscard]] bool probing();

// Jump: the finder arms one id; the page that owns it scrolls it into view once, then a short pulse marks it.
void focus(ImGuiID id);
[[nodiscard]] bool consume_focus(ImGuiID id);
[[nodiscard]] bool pending_focus();
void clear_focus();
[[nodiscard]] float ring_alpha(ImGuiID id);

// Section of the row being revealed right now, for one frame: a card whose title matches scrolls itself into view, so
// a row near a card's bottom is not left outside the page's visible area.
[[nodiscard]] std::string_view focus_section();

// Extra search words for a label, in one place. Labels that already read well carry none.
[[nodiscard]] std::string_view alias(std::string_view label);
} // namespace ui::control_index
