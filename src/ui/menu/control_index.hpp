#pragma once
#include <imgui.h>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The menu's own list of the rows it can draw. Rows record themselves as they are submitted, a probe pass records the
// pages that have not been visited, and pages that draw without the shared helpers register their own controls next to
// the draw code. Nothing here is written out by hand, so a renamed row cannot leave a stale entry behind. Every row
// that is visible on the page while it draws is indexed, including greyed-out ones.
namespace ui::control_index
{
enum class level : unsigned char
{
    page,    // the tab itself
    subtab,  // a tab inside a page
    section, // a card or panel title
    control, // a row the shared helpers or a page registered
    dynamic, // runtime content: script names, config files; jumps to the page only
};

enum class source : unsigned char
{
    live,  // recorded by the page that is on screen
    probe, // recorded by the hidden pass
};

struct entry
{
    ImGuiID id{};
    std::string page;
    std::string subtab;
    std::string section;
    // Every enclosing section, outermost first. The innermost alone is not enough to tell two rows apart when the same
    // card title ("DETAILS", "Glow") appears under different parents; the finder shows the whole chain.
    std::vector<std::string> sections;
    std::string label;
    // Owning row of a control drawn inside that row's popup, empty otherwise.
    std::string owner;
    ImGuiID owner_id{};
    // The whole popup chain, outermost first, ending with `owner`. A row two popups deep cannot be drawn until every
    // ancestor is open, so a jump arms all of them, not just the immediate owner.
    std::vector<std::string> owners;
    std::vector<ImGuiID> owner_ids;
    // Recorded while a disabled scope is open (Walk Bot off, no config folder): the finder still lists the row, marked.
    bool locked{};
    level kind{level::control};
    source from{source::live};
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
// settings-popup chain; rows drawn inside a popup are skipped there and recorded through popup_scope instead.
ImGuiID record_row(const char* label, std::span<const std::string_view> popups);

// For pages and widgets that draw without the shared row helpers: call this next to the draw code with the label the
// control shows. The entry takes the page, subtab and section that are current at that moment.
ImGuiID register_entry(const char* label);
// Runtime content (a loaded script, a named config): a page-level hit that jumps to the page and nothing else.
ImGuiID register_dynamic(const char* label);

// Content of the popup that belongs to `owner`: rows drawn inside the scope are indexed with the owning row, so the
// finder can jump to the page, open the popup and highlight the row that owns it.
class popup_scope
{
public:
    explicit popup_scope(const char* owner);
    ~popup_scope();
    popup_scope(const popup_scope&) = delete;
    popup_scope& operator=(const popup_scope&) = delete;

private:
    bool pushed_ = false;
};

// Armed by a jump into popup content; the owning helper opens its popup once, then the request is gone. The owner is
// the row id the helper has just recorded. Calls accumulate: a nested target arms every ancestor in its chain.
void request_popup(ImGuiID owner_id);
[[nodiscard]] bool popup_requested();

// The id a section entry uses, so the card that draws it can take the jump and scroll itself into view.
[[nodiscard]] ImGuiID section_id(const char* section);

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
// A second target that must light up together with the primary: content drawn inside the owning row's popup marks both
// the row that was searched for and the row that owns it, so neither the feature nor its container is lost.
void focus_detail(ImGuiID id);
[[nodiscard]] bool consume_focus(ImGuiID id);
[[nodiscard]] bool pending_focus();
void clear_focus();
// Clears the pending id and any ring still breathing: a jump that marks nothing (a page or a tab) replaces the previous
// reveal entirely instead of leaving the old row to ring on a page the player has already left.
void clear_reveal();
[[nodiscard]] float ring_alpha(ImGuiID id);
// Rows a page draws itself (runtime content: a config name) never call consume_focus: this takes the armed jump on the
// frame the row draws and answers the same breath ring_alpha would.
[[nodiscard]] float reveal_ring(ImGuiID id);
// The same, for a shared widget (button, switch, input) that was registered by its label: the widget has no row id of
// its own, so it recomputes the id register_dynamic made and marks itself when that is what the finder is waiting for.
[[nodiscard]] float reveal_dynamic(const char* label);

// Section of the row being revealed right now, for one frame: a card whose title matches scrolls itself into view, so
// a row near a card's bottom is not left outside the page's visible area.
[[nodiscard]] std::string_view focus_section();

// Extra search words for a label, in one place. Labels that already read well carry none.
[[nodiscard]] std::string_view alias(std::string_view label);
} // namespace ui::control_index
