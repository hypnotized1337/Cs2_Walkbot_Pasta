#include <stdafx.hpp>
#include <render/presentation.hpp>
#include <render/text/localization.hpp>
#include <ui/astral/draw.hpp>
#include <ui/astral/theme.hpp>
#include <ui/astral/widgets.hpp>
#include <ui/menu/control_index.hpp>
#include <ui/menu/internal.hpp>
#include <ui/menu/menu.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ui
{
using namespace ui::menu::detail;

namespace
{
// Measured off the 1:1 reference clip: a 200x20 plate parked 10 px inside the bar's right edge, its text starting 12 px
// in, the magnifier 20 px to its left and outside the plate. The plate is the clip's lighter fill, not the bar's.
constexpr float k_field_width = 200.0f;
constexpr float k_field_height = 20.0f;
constexpr float k_field_rounding = 4.0f;
constexpr float k_field_text_size = 12.5f;
constexpr float k_field_pad_x = 12.0f;
constexpr float k_field_right_inset = 10.0f;
// The plate opens out of the glyph in 0.18 s; the reference only shows the settled state, and without it the glyph would
// jump 200 px the frame it is clicked.
constexpr float k_field_open_time = 0.18f;
// Footer strip height, kept in step with k_footer_height in astral/menu.cpp: the plate is centred in it.
constexpr float k_bar_height = 32.0f;
constexpr float k_icon_gap = 20.0f;
constexpr float k_icon_hit = 30.0f;
// The caret soft-blinks: bright where a keystroke left it, faint but still visible at the far end of the cycle.
constexpr float k_caret_period = 1.1f;
constexpr float k_caret_min_alpha = 0.25f;
constexpr float k_caret_width = 1.0f;
// Results: one line each, label then where it lives, the whole list hanging directly above the field it belongs to:
// right edges aligned, so it reads as the field's dropdown rather than a panel parked somewhere in the menu.
constexpr float k_list_width = 280.0f;
// The panel hangs inside the page container, whose clip ends exactly at the footer line: the gap keeps the panel's
// own border off that edge instead of half-clipping it.
constexpr float k_list_gap = 8.0f;
constexpr float k_finder_row_height = 26.0f;
constexpr float k_list_pad = 8.0f;
constexpr int k_rows_visible = 10;
// Results wear the opened-dropdown surface: same rounding and drop shadow as a combo list, one hairline instead of a
// popup ring. The path line is the menu's small type, not a shrunken body face.
constexpr float k_list_rounding = 6.0f;
constexpr float k_list_shadow = 14.0f;
constexpr float k_detail_text_size = 11.0f;

[[nodiscard]] char lower_char(const char value)
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
}

// Matching ignores case, spaces and hyphens, so "bunny hop", "bunnyhop" and "BUNNY-HOP" are the same query.
[[nodiscard]] std::string normalized(const std::string_view text)
{
    auto out = std::string{};
    out.reserve(text.size());
    for (const char value : text)
    {
        if (value == ' ' || value == '-' || value == '_')
            continue;
        out.push_back(lower_char(value));
    }
    return out;
}

[[nodiscard]] bool contains_text(const std::string& haystack, const std::string& needle)
{
    return !needle.empty() && haystack.find(needle) != std::string::npos;
}

[[nodiscard]] bool word_matches(const std::string_view words, const std::string& needle, const bool prefix_only)
{
    std::size_t start = 0;
    while (start < words.size())
    {
        auto end = words.find(' ', start);
        if (end == std::string_view::npos)
            end = words.size();
        const auto word = normalized(words.substr(start, end - start));
        if (prefix_only ? word.starts_with(needle) : word == needle)
            return true;
        start = end + 1;
    }
    return false;
}

// A near miss: every letter of the query appears in order but not next to each other, so "wlkbot" still finds
// "Enable Walk Bot". The first letter must start a word, though: letting the match begin anywhere in the label is what
// turned "hits" into a hit on "Inherit Global Settings" (h in Inherit, then i, t and s further down), filling the list
// with rows that had nothing to do with the query.
[[nodiscard]] bool near_match(const std::string_view text, const std::string& needle)
{
    if (needle.size() < 2 || needle.size() > text.size())
        return false;
    for (auto start = std::size_t{0}; start < text.size(); ++start)
    {
        const auto boundary = start == 0 || !std::isalnum(static_cast<unsigned char>(text[start - 1]));
        if (!boundary || lower_char(text[start]) != needle[0])
            continue;
        auto at = std::size_t{1};
        if (at == needle.size())
            return true;
        for (auto i = start + 1; i < text.size() && at < needle.size(); ++i)
        {
            if (lower_char(text[i]) == needle[at])
                ++at;
        }
        if (at == needle.size())
            return true;
    }
    return false;
}

[[nodiscard]] bool matches(const control_index::entry& item, const std::string& needle)
{
    if (needle.empty())
        return false;
    const auto label = normalized(item.label);
    const auto extra = normalized(control_index::alias(item.label));
    return contains_text(label, needle) || contains_text(normalized(item.section), needle) ||
           contains_text(normalized(item.page), needle) || contains_text(normalized(item.subtab), needle) ||
           contains_text(extra, needle) || near_match(item.label, needle) ||
           near_match(control_index::alias(item.label), needle);
}

// Exact label, label prefix, label substring, then the alias table (exact word, word prefix, substring), then a hit on
// the section or the page, and last a near miss.
[[nodiscard]] int rank(const control_index::entry& item, const std::string& needle)
{
    const auto label = normalized(item.label);
    if (label == needle)
        return 0;
    if (label.starts_with(needle))
        return 1;
    if (contains_text(label, needle))
        return 2;
    const auto extra = control_index::alias(item.label);
    if (word_matches(extra, needle, false))
        return 3;
    if (word_matches(extra, needle, true))
        return 4;
    if (contains_text(normalized(extra), needle))
        return 5;
    if (near_match(item.label, needle) || near_match(extra, needle))
        return 7;
    return 6;
}

// Every part of the path a row lives at, outermost first. Only the tail is ever shown (that is what tells duplicates
// apart) and only when two results share a label, so a normal result keeps the whole row for its name.
[[nodiscard]] std::vector<std::string_view> path_parts(const control_index::entry& item)
{
    auto parts = std::vector<std::string_view>{};
    parts.push_back(item.page);
    if (!item.subtab.empty())
        parts.push_back(item.subtab);
    if (item.sections.empty())
    {
        if (!item.section.empty())
            parts.push_back(item.section);
    }
    else
    {
        for (const auto& section : item.sections)
            parts.push_back(section);
    }
    if (item.owners.empty())
    {
        if (!item.owner.empty())
            parts.push_back(item.owner);
    }
    else
    {
        for (const auto& owner : item.owners)
            parts.push_back(owner);
    }
    return parts;
}

// Parts joined the way the finder writes a path, skipping the empty ones (a row has no tab, a page row has no owner).
[[nodiscard]] std::string join_tags(const std::initializer_list<std::string_view> parts)
{
    auto text = std::string{};
    for (const auto part : parts)
    {
        if (part.empty())
            continue;
        if (!text.empty())
            text += " \xE2\x80\xBA ";
        text += part;
    }
    return text;
}

[[nodiscard]] std::string tail_join(const std::vector<std::string_view>& parts, const std::size_t count)
{
    const auto first = parts.size() > count ? parts.size() - count : 0;
    auto text = std::string{};
    for (auto i = first; i < parts.size(); ++i)
    {
        if (!text.empty())
            text += " \xE2\x80\xBA ";
        text += parts[i];
    }
    return text;
}

// Compact ways to say where an entry lives, shortest and least detailed first. A group of results sharing one label takes
// the first candidate that is different for every member: six weapon groups of "Inherit Global Settings" on two pages
// differ by page and tab, so they get "Aimbot \xE2\x80\xBA Pistol" rather than the whole path, which used to be wide enough
// to be drawn over the name. The full path is the last resort and is unique by construction.
[[nodiscard]] std::vector<std::string> tag_candidates(const control_index::entry& item)
{
    const auto& owner = item.owners.empty() ? item.owner : item.owners.back();
    const auto& section = item.sections.empty() ? item.section : item.sections.back();
    const auto path = path_parts(item);
    return {
        owner,
        item.page,
        item.subtab,
        section,
        join_tags({item.page, item.subtab}),
        join_tags({item.subtab, section}),
        join_tags({section, owner}),
        join_tags({item.page, section}),
        join_tags({item.page, item.subtab, section}),
        tail_join(path, path.size()),
    };
}

struct match_t
{
    const control_index::entry* item{};
    int score{};
    int page_first{};
    int order{};
};
} // namespace

void menu_t::open_finder()
{
    m_finder_open = true;
    m_finder_focus_pending = true;
    m_finder_select_all = false;
    m_finder_selection = 0;
    m_finder_scroll = 0.0f;
    m_finder_query[0] = '\0';
    // Rows off the current page only record while the finder is up; the index drops that work again when it closes, so a
    // closed finder costs nothing per frame.
    control_index::set_recording(true);
}

void menu_t::close_finder()
{
    m_finder_open = false;
    // The plate keeps drawing while it folds back into the glyph; only the state that decides what is pending ends here.
    m_finder_query[0] = '\0';
    m_finder_selection = 0;
    m_finder_scroll = 0.0f;
    m_finder_focus_pending = false;
    m_finder_select_all = false;
    control_index::set_recording(false);
}

void menu_t::jump_to(const control_index::entry& item)
{
    // A stale or hand-made entry switches the menu to nothing; it is not reported, since the footer no longer claims a
    // control was missing.
    auto target_page = -1;
    for (int i = 0; i < k_page_count; ++i)
    {
        if (item.page == k_page_names[i])
        {
            target_page = i;
            break;
        }
    }
    if ((item.id == 0 && item.owner_id == 0) || target_page < 0)
        return;
    // A new jump replaces the previous reveal completely. Without this, jumping to a page while an earlier row's id was
    // still pending left that id armed forever: the page switch sets m_reveal_frames negative, so the shell timer that
    // would have cleared it never runs, and a row drawn much later could take a ring nobody asked for.
    control_index::clear_reveal();
    const auto page_changed = m_page != target_page;
    const auto previous_weapon = m_weapon_group;
    const auto previous_visual = m_visual_group;
    const auto previous_misc = m_misc_group;
    const auto& subtab = item.subtab;
    if (page_changed)
    {
        reset_content_animation();
        m_page = target_page;
    }
    // Only Aimbot and Triggerbot carry the weapon subtab; "Global" is the page without one. The bound is i + 1 < count:
    // reading k_weapon_groups[i + 1] on the last iteration runs one past the array.
    m_weapon_group = -1;
    if (target_page <= 1)
    {
        for (int i = 0; i + 1 < k_weapon_group_count; ++i)
        {
            if (subtab == k_weapon_groups[i + 1])
            {
                m_weapon_group = i;
                break;
            }
        }
    }
    else if (target_page == 2)
    {
        for (int i = 0; i < k_visual_group_count; ++i)
        {
            if (subtab == k_visual_groups[i])
            {
                m_visual_group = i;
                break;
            }
        }
    }
    else if (target_page == 5)
    {
        for (int i = 0; i < k_misc_group_count; ++i)
        {
            if (subtab == k_misc_groups[i])
            {
                m_misc_group = i;
                break;
            }
        }
    }
    // Same page, different tab: the content changes and pops under the strip just as a click on that tab does. A row
    // found on the tab already shown must not replay the pop.
    if (!page_changed && (m_weapon_group != previous_weapon || m_visual_group != previous_visual ||
                          m_misc_group != previous_misc))
        reset_subtab_animation();
    close_finder();
    // The row draws from the next frame with this id pending: it scrolls itself into view and wears the ring for a
    // moment. If no row takes it, the shell clears the id after a few frames instead of leaving it waiting forever.
    switch (item.kind)
    {
    case control_index::level::control:
        // Content inside a popup highlights the control that was searched for and the row that owns the popup: the
        // owner has to scroll into view (the popup opens at it), and the feature itself must not lose its own mark.
        control_index::focus(item.owner_id != 0 ? item.owner_id : item.id);
        if (item.owner_id != 0)
        {
            control_index::focus_detail(item.id);
            // Every ancestor, outermost first: a row inside Chams > On Hit Chams > Ghost Appearance only exists once
            // each of those popups is open. Arming just the nearest owner left the deeper results unclickable.
            for (const auto owner_id : item.owner_ids)
                control_index::request_popup(owner_id);
        }
        m_reveal_frames = 0;
        break;
    case control_index::level::section: control_index::focus(item.id); m_reveal_frames = 0; break;
    case control_index::level::dynamic:
        // A named config or script marks its own tile: the jump switches the page and the row takes the ring. A dynamic
        // entry that lives in a popup (a dropdown option, a multiselect checkbox) instead marks the owning row and
        // opens the popups above it, exactly like a popup row.
        control_index::focus(item.owner_id != 0 ? item.owner_id : item.id);
        if (item.owner_id != 0)
        {
            control_index::focus_detail(item.id);
            for (const auto owner_id : item.owner_ids)
                control_index::request_popup(owner_id);
        }
        m_reveal_frames = 0;
        break;
    default:
        // A tab has nothing on the page to mark: the switch itself is the answer.
        m_reveal_frames = -1;
        break;
    }
}

void menu_t::draw_finder_field()
{
    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;
    auto* draw = ImGui::GetWindowDrawList();
    // The footer field is an overlay, not a row: whatever cursor the menu handed over is handed straight back, so the
    // plate's animation cannot reflow anything the menu submits after it.
    const auto layout_cursor = ImGui::GetCursorScreenPos();

    // Esc is taken here, before the field draws: ImGui's own input handling reverts the query on Esc and would eat the
    // key, leaving the plate up over an empty field. Closing first clears the query the same way a mistyped search
    // should.
    if (m_finder_open && ImGui::IsKeyPressed(ImGuiKey_Escape))
        close_finder();

    // The plate's width is the only thing that animates: it opens out of the glyph, and stops where the clip's does.
    const auto delta = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    m_finder_field_anim =
        std::clamp(m_finder_field_anim + (m_finder_open ? 1.0f : -1.0f) * delta / k_field_open_time, 0.0f, 1.0f);
    const auto grow = 1.0f - std::pow(1.0f - m_finder_field_anim, 3.0f);

    // Right edge pinned inside the bar, left edge travelling, the glyph riding it; fully open, the foot space between
    // the glyph and the plate is k_icon_gap.
    const auto bar_center = g_menu_max.y - k_bar_height * 0.5f;
    const auto right = g_menu_max.x - k_field_right_inset;
    m_finder_field_min = ImVec2{right - k_field_width * grow, bar_center - k_field_height * 0.5f};
    m_finder_field_max = ImVec2{right, bar_center + k_field_height * 0.5f};
    const auto icon_center = ImVec2{m_finder_field_min.x - k_icon_gap, bar_center};
    m_finder_icon_min = ImVec2{icon_center.x - k_icon_hit * 0.5f, g_menu_max.y - k_bar_height};
    m_finder_icon_max = ImVec2{icon_center.x + k_icon_hit * 0.5f, g_menu_max.y};

    // The glyph keeps the footer's eased taper (rest 0.45, hover 0.7, press 1) and stays brightest while the finder is
    // up, so the corner reads as one control in both states.
    ImGui::SetCursorScreenPos(m_finder_icon_min);
    ImGui::InvisibleButton("##footer_search", ImVec2{k_icon_hit, k_bar_height - 2.0f});
    const auto hovered = ImGui::IsItemHovered();
    const auto target = ImGui::IsItemActive() ? 1.0f : hovered ? 0.7f : (m_finder_open ? 1.0f : 0.45f);
    auto* storage = ImGui::GetStateStorage();
    const auto alpha_id = ImGui::GetID("##footer_search_alpha");
    const auto held = storage->GetFloat(alpha_id, target);
    const auto alpha = held + (target - held) * (1.0f - std::exp(-delta * 14.0f));
    storage->SetFloat(alpha_id, alpha);
    if (hovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!m_finder_open)
            astral::widgets::glyph_hint(render::localization::tr("Search"), "Ctrl+F",
                                        {ImGui::GetItemRectMax().x, ImGui::GetItemRectMin().y - 34.0f}, 1.0f);
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        if (m_finder_open)
            close_finder();
        else
            open_finder();
    }
    context.icons.draw(draw, astral::icon_id::search, icon_center,
                       IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha)));
    // The glyph's hit box rides the open edge; the layout cursor does not.
    ImGui::SetCursorScreenPos(layout_cursor);

    if (m_finder_field_anim <= 0.0f)
        return;

    // The plate is the menu's input surface, the one combos and text rows already use, so the field reads as part of
    // the footer instead of a popup dropped onto it.
    draw->AddRectFilled(m_finder_field_min, m_finder_field_max, packed(pal.frame), k_field_rounding);

    // A one-pixel accent line grows along the plate's bottom edge with it, so opening the search reads as one motion
    // from the glyph out to the whole bar; it fades out on close with the plate.
    const auto accent_line = ImGui::GetColorU32(ImVec4{pal.accent.x, pal.accent.y, pal.accent.z, 0.5f + 0.4f * grow});
    draw->AddRectFilled({m_finder_field_min.x, m_finder_field_max.y - 1.0f},
                        {m_finder_field_min.x + (m_finder_field_max.x - m_finder_field_min.x) * grow,
                         m_finder_field_max.y},
                        accent_line, 1.0f);

    if (!m_finder_open)
        return;

    if (m_finder_focus_pending)
    {
        ImGui::SetKeyboardFocusHere();
        m_finder_focus_pending = false;
        // The caret starts its blink bright at the focus, not wherever the last keystroke left it.
        m_finder_typed_at = ImGui::GetTime();
    }
    auto* font = context.fonts.bold != nullptr ? context.fonts.bold : context.fonts.regular;
    auto flags = ImGuiInputTextFlags{0};
    if (m_finder_select_all)
        flags |= ImGuiInputTextFlags_AutoSelectAll;
    ImGui::SetCursorScreenPos(m_finder_field_min);
    // The width follows the plate: the field's right edge stays pinned to the bar's inset on every frame, so the
    // window's content rect never grows past it and no scroll target is ever raised for the focused input.
    ImGui::SetNextItemWidth(m_finder_field_max.x - m_finder_field_min.x);
    ImGui::PushFont(font, k_field_text_size);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2{k_field_pad_x, (k_field_height - k_field_text_size) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, k_field_rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 1.0f, 1.0f, 1.0f});
    auto selection = ImGui::ColorConvertU32ToFloat4(packed(pal.accent));
    selection.w = 0.35f;
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, selection);
    // ImGui's caret switches on and off; this field fades its own, so the stock one is kept invisible.
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    // No hint text: an empty plate with its blinking caret is what the clip shows.
    ImGui::InputText("##finder_query", m_finder_query, sizeof(m_finder_query), flags);
    const auto edited = ImGui::IsItemEdited();
    const auto active = ImGui::IsItemActive();
    const auto item_min = ImGui::GetItemRectMin();
    // Own caret: one pixel, nearly the plate's full height, fading rather than clicking off so the eye keeps its place.
    if (active && font != nullptr)
    {
        if (ImGui::IsItemActivated())
            m_finder_typed_at = ImGui::GetTime();
        if (auto* state = ImGui::GetInputTextState(ImGui::GetItemID()))
        {
            const auto length = static_cast<int>(std::strlen(m_finder_query));
            const auto caret = std::clamp(state->GetCursorPos(), 0, length);
            const auto prefix = font->CalcTextSizeA(k_field_text_size, FLT_MAX, 0.0f, m_finder_query,
                                                    m_finder_query + caret)
                                    .x;
            const auto caret_x = std::floor(item_min.x + k_field_pad_x - state->Scroll.x + prefix);
            const auto phase = static_cast<float>(ImGui::GetTime() - m_finder_typed_at) * 6.2831853f / k_caret_period;
            const auto alpha_caret = k_caret_min_alpha + (1.0f - k_caret_min_alpha) * (0.5f + 0.5f * std::cos(phase));
            draw->PushClipRect(ImVec2{m_finder_field_min.x + 3.0f, m_finder_field_min.y},
                               ImVec2{m_finder_field_max.x - 3.0f, m_finder_field_max.y}, true);
            draw->AddRectFilled(ImVec2{caret_x, m_finder_field_min.y + 2.0f},
                                ImVec2{caret_x + k_caret_width, m_finder_field_max.y - 2.0f},
                                IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha_caret)));
            draw->PopClipRect();
        }
    }
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
    ImGui::PopFont();
    m_finder_select_all = false;
    if (edited)
    {
        m_finder_selection = 0;
        m_finder_scroll = 0.0f;
        m_finder_typed_at = ImGui::GetTime();
    }
    ImGui::SetCursorScreenPos(layout_cursor);
}

void menu_t::draw_finder(const float display_width, const float display_height)
{
    (void)display_width;
    (void)display_height;
    if (!m_finder_open || m_finder_query[0] == '\0')
        return;
    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;

    // The matches are settled first: the panel's height follows the row count.
    const auto needle = normalized(m_finder_query);
    auto found = std::vector<match_t>{};
    const auto here = k_page_names[m_page];
    auto order = 0;
    for (const auto& item : control_index::entries())
    {
        if (!matches(item, needle))
            continue;
        // A page or tab hit is a fallback only for a loose match: it just switches where you are, so it must not
        // outrank a real control that happens to mention the word. When the query is the tab's own name ("aimbot"),
        // the tab IS the answer -- the old flat penalty ranked it below every row that merely lives on that page, which
        // buried it at the bottom of the list and made typing the name look like it did nothing.
        const auto score = rank(item, needle);
        const auto tab = item.kind == control_index::level::page || item.kind == control_index::level::subtab;
        const auto fallback = tab && score > 1 ? 8 : 0;
        found.push_back({&item, fallback + score, item.page == here ? 0 : 1, order++});
    }
    std::stable_sort(found.begin(), found.end(), [](const match_t& left, const match_t& right) {
        if (left.score != right.score)
            return left.score < right.score;
        if (left.page_first != right.page_first)
            return left.page_first < right.page_first;
        return left.order < right.order;
    });
    const auto count = static_cast<int>(found.size());

    // Only labels that repeat get a tag. For each such group the shortest path tail that is unique inside the group is
    // kept -- usually just the owning popup ("Chams Visible") or the card -- instead of the whole page path, so the
    // tag is short and the label itself is never squeezed out of the row.
    auto tags = std::vector<std::string>(found.size());
    {
        auto groups = std::unordered_map<std::string, std::vector<std::size_t>>{};
        for (auto i = std::size_t{0}; i < found.size(); ++i)
            groups[render::localization::tr(found[i].item->label.c_str())].push_back(i);
        for (const auto& group : groups)
        {
            const auto& members = group.second;
            if (members.size() < 2)
                continue;
            auto candidates = std::vector<std::vector<std::string>>{};
            candidates.reserve(members.size());
            for (const auto index : members)
                candidates.push_back(tag_candidates(*found[index].item));
            const auto depth = candidates.front().size();
            // The full path is the fallback, never a blank tag: two rows can only share a label and an id if every part
            // of the path matches, and those are one entry.
            auto chosen = depth - 1;
            for (auto layer = std::size_t{0}; layer + 1 < depth; ++layer)
            {
                auto unique = true;
                for (auto a = std::size_t{0}; a < candidates.size() && unique; ++a)
                {
                    for (auto b = a + 1; b < candidates.size(); ++b)
                    {
                        if (candidates[a][layer].empty() || candidates[a][layer] == candidates[b][layer])
                        {
                            unique = false;
                            break;
                        }
                    }
                }
                if (!unique)
                    continue;
                chosen = layer;
                break;
            }
            for (auto i = std::size_t{0}; i < candidates.size(); ++i)
                tags[members[i]] = candidates[i][chosen];
        }
    }

    // Drawn into the page's own window instead of a window of its own. A separate window kept its position in the
    // shell's layout coordinates, and ImGui could clamp it or size it a frame late, which is how the panel ended up
    // over the footer; here it shares the shell's transform and clip and is anchored directly above the field on
    // every frame. The anchor comes from the shell rect rather than the field's animated rect, so it is exact even on
    // the frame the finder opens.
    const auto right = g_menu_max.x - k_field_right_inset;
    const auto bottom = g_menu_max.y - k_bar_height * 0.5f - k_field_height * 0.5f - k_list_gap;
    const auto width = std::min(k_list_width, right - g_menu_min.x - 12.0f);
    const auto available_rows =
        static_cast<int>((bottom - g_menu_min.y - 8.0f - k_list_pad * 2.0f) / k_finder_row_height);
    const auto rows = std::max(1, std::min({count, k_rows_visible, available_rows}));
    const auto window_height = static_cast<float>(rows) * k_finder_row_height;
    const auto panel_min = ImVec2{right - width, bottom - window_height - k_list_pad * 2.0f};
    const auto panel_max = ImVec2{right, bottom};
    const auto rows_min = ImVec2{panel_min.x + k_list_pad, panel_min.y + k_list_pad};
    const auto rows_max = ImVec2{panel_max.x - k_list_pad, panel_max.y - k_list_pad};
    // The field's settled rect, derived from the same anchor: the panel is drawn before the footer, so the animated
    // rects the field publishes would still be last frame's here, and a click on the field must never read as outside.
    const auto bar_center = bottom + k_list_gap + k_field_height * 0.5f;
    const auto field_min = ImVec2{right - k_field_width, bottom + k_list_gap};
    const auto field_max = ImVec2{right, bottom + k_list_gap + k_field_height};
    const auto icon_min = ImVec2{field_min.x - k_icon_gap - k_icon_hit * 0.5f, bar_center - k_bar_height * 0.5f};
    const auto icon_max = ImVec2{field_min.x - k_icon_gap + k_icon_hit * 0.5f, bar_center + k_bar_height * 0.5f};
    const auto layout_cursor = ImGui::GetCursorScreenPos();

    auto* draw = ImGui::GetWindowDrawList();
    auto* font = context.fonts.bold != nullptr ? context.fonts.bold : context.fonts.regular;
    auto* regular = context.fonts.regular;
    // The drop shadow is emitted into the page's list so it can fade past the panel's edges; the panel itself is a
    // child window of the page, which is what lets its rows take the pointer from the controls they cover.
    draw->PushClipRect(g_menu_min, g_menu_max, true);
    astral::draw::glow(draw, panel_min, panel_max, k_list_rounding, ImGui::GetColorU32(ImVec4{0.0f, 0.0f, 0.0f, 0.30f}),
                       k_list_shadow, ImVec2{0.0f, 4.0f});
    draw->PopClipRect();
    // The body goes into the page's list too: its clip is the whole page, so the border and the rounded corners draw
    // whole, and the child below only carries the rows.
    draw->AddRectFilled(panel_min, panel_max, packed(pal.dropdown), k_list_rounding);
    draw->AddRect(panel_min, panel_max, packed(astral::draw::fade(pal.popup_border, 0.55f)), k_list_rounding, 0, 1.0f);

    const control_index::entry* chosen{};
    ImGui::SetCursorScreenPos(panel_min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    // The return value only says whether the child was culled; its contents are skipped either way and EndChild is
    // always required, so it is not a branch here.
    static_cast<void>(ImGui::BeginChild("##finder_panel", ImVec2{width, panel_max.y - panel_min.y}, ImGuiChildFlags_None,
                                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                           ImGuiWindowFlags_NoBackground));
    draw = ImGui::GetWindowDrawList();

    if (count == 0)
    {
        const auto none = std::string{render::localization::tr("No results")};
        if (regular != nullptr)
        {
            const auto none_width = astral::draw::text_width(regular, k_detail_text_size, none.c_str());
            astral::draw::text_cap_centered(draw, regular, k_detail_text_size, panel_min.x + (width - none_width) * 0.5f,
                                            panel_min.y + (panel_max.y - panel_min.y) * 0.5f, packed(pal.text_dim),
                                            none.c_str());
        }
    }
    else
    {
        const auto& io = ImGui::GetIO();
        const auto keyboard = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
        if (keyboard != 0)
            m_finder_selection = (std::clamp(m_finder_selection + keyboard, 0, count - 1) + count) % count;
        // The slot shows ten rows; the rest stay reachable with the wheel or the arrows. The offset belongs to the
        // panel because there is no window left to scroll.
        const auto content_height = static_cast<float>(count) * k_finder_row_height;
        if (ImGui::IsMouseHoveringRect(panel_min, panel_max, false))
            m_finder_scroll -= io.MouseWheel * k_finder_row_height * 2.0f;
        if (keyboard != 0)
        {
            // The keyboard keeps its row inside the slot instead of asking a window to scroll to it.
            const auto row_start = static_cast<float>(m_finder_selection) * k_finder_row_height;
            if (row_start < m_finder_scroll)
                m_finder_scroll = row_start;
            else if (row_start + k_finder_row_height > m_finder_scroll + window_height)
                m_finder_scroll = row_start + k_finder_row_height - window_height;
        }
        m_finder_scroll = std::clamp(m_finder_scroll, 0.0f, std::max(0.0f, content_height - window_height));
        auto jump = false;
        if (font != nullptr)
        {
            draw->PushClipRect(rows_min, rows_max, true);
            for (int index = 0; index < count; ++index)
            {
                // Snapped to a whole pixel: a fractional scroll put the selection wash and the text on half pixels, which
                // read as the highlight being a hair off the row it belongs to.
                const auto row_top = std::floor(rows_min.y + static_cast<float>(index) * k_finder_row_height -
                                                m_finder_scroll + 0.5f);
                // Only the rows inside the slot exist as items: a row scrolled out of it must not leave a click target
                // behind on the page above.
                if (row_top + k_finder_row_height <= rows_min.y || row_top >= rows_max.y)
                    continue;
                const auto& item = *found[static_cast<std::size_t>(index)].item;
                const auto row_min = ImVec2{rows_min.x, row_top};
                const auto row_max = ImVec2{rows_max.x, row_top + k_finder_row_height};
                ImGui::SetCursorScreenPos(row_min);
                ImGui::PushID("##finder_rows");
                ImGui::PushID(index);
                ImGui::InvisibleButton("##finder_result", ImVec2{rows_max.x - rows_min.x, k_finder_row_height});
                const auto hovered = ImGui::IsItemHovered();
                const auto clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                ImGui::PopID();
                ImGui::PopID();
                // The mouse takes the selection only while it moves, so a parked cursor cannot fight the arrows.
                if (hovered && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f))
                    m_finder_selection = index;
                const auto selected = index == m_finder_selection;
                // Selection is the accent washing the row, the way a picked dropdown item brightens; the bar on the
                // left is the only flat accent shape, so a row reads as chosen without a second border.
                if (selected)
                {
                    draw->AddRectFilled(row_min, row_max, packed(astral::draw::mix(pal.dropdown, pal.accent, 0.18f)),
                                        4.0f);
                    draw->AddRectFilled(ImVec2{row_min.x + 3.0f, row_min.y + 6.0f},
                                        ImVec2{row_min.x + 5.0f, row_max.y - 6.0f}, packed(pal.accent), 1.0f);
                }
                else if (hovered)
                {
                    draw->AddRectFilled(row_min, row_max, packed(astral::draw::mix(pal.dropdown, pal.text, 0.05f)),
                                        4.0f);
                }
                const auto center_y = row_min.y + k_finder_row_height * 0.5f;
                const auto* label_text = render::localization::tr(item.label.c_str());
                const auto label_x = row_min.x + 13.0f;
                // The name owns the row. Only a repeated label carries a tag, and the tag gives way to the name: when
                // there is no room left for it, the tag is clipped from the left, never the label.
                const auto& tag = tags[static_cast<std::size_t>(index)];
                const auto label_width = astral::draw::text_width(font, k_field_text_size, label_text);
                const auto label_limit = row_max.x - 13.0f;
                const auto label_colour = packed(item.locked ? pal.text_dim : (selected ? pal.text : pal.text_soft));
                draw->PushClipRect(ImVec2{label_x, row_min.y}, ImVec2{label_limit, row_max.y}, true);
                astral::draw::text_cap_centered(draw, font, k_field_text_size, label_x, center_y, label_colour,
                                                label_text);
                draw->PopClipRect();
                if (regular != nullptr && !tag.empty())
                {
                    const auto tag_width = astral::draw::text_width(regular, k_detail_text_size, tag.c_str());
                    const auto tag_x = label_limit - tag_width;
                    // The tag starts to the right of the name, never on top of it: when the whole tag does not fit, its
                    // leading part is clipped instead of being drawn over the label. max(), not min() -- the old clip
                    // began at the tag's own left edge, which was exactly the overlap it was meant to prevent.
                    const auto tag_left = std::max(tag_x, label_x + label_width + 10.0f);
                    if (tag_left < label_limit - 8.0f)
                    {
                        draw->PushClipRect(ImVec2{tag_left, row_min.y}, ImVec2{label_limit, row_max.y}, true);
                        astral::draw::text_cap_centered(draw, regular, k_detail_text_size, tag_x, center_y,
                                                        packed(pal.text_dim), tag.c_str());
                        draw->PopClipRect();
                    }
                }
                if (clicked)
                {
                    m_finder_selection = index;
                    jump = true;
                    break;
                }
            }
            draw->PopClipRect();
        }
        const auto enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
        if (jump || enter)
            chosen = found[static_cast<std::size_t>(std::clamp(m_finder_selection, 0, count - 1))].item;
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    ImGui::SetCursorScreenPos(layout_cursor);
    // The restore has to be followed by an item: since 1.89 a bare SetCursorScreenPos left at the end of a window reads
    // as an attempt to grow its content behind ImGui's back, and the check for that is an assertion that Debug builds
    // turn into abort() -- it fired on the first keystroke, when this panel appeared inside the page child. The dummy is
    // that item; it costs the page one line of spacing only while the panel is up.
    ImGui::Dummy(ImVec2{0.0f, 0.0f});
    // The jump is taken after the panel closes, so the child window and its style stack are never left open by a
    // return in the middle of the frame.
    if (chosen != nullptr)
    {
        jump_to(*chosen);
        return;
    }
    // A click anywhere but the field or the glyph folds the finder and clears the query. The glyph toggles on its own,
    // so its hit area is left out: opening it must not read as outside. Esc is handled by the field, before ImGui's own
    // input reverts the text and swallows the key.
    if (m_finder_open && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseHoveringRect(panel_min, panel_max, false) &&
        !ImGui::IsMouseHoveringRect(field_min, field_max, false) &&
        !ImGui::IsMouseHoveringRect(icon_min, icon_max, false))
        close_finder();
}
} // namespace ui
