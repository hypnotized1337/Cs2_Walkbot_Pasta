#include <stdafx.hpp>
#include <render/presentation.hpp>
#include <render/text/localization.hpp>
#include <ui/astral/theme.hpp>
#include <ui/astral/widgets.hpp>
#include <ui/menu/control_index.hpp>
#include <ui/menu/internal.hpp>
#include <ui/menu/menu.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace ui
{
using namespace ui::menu::detail;

namespace
{
constexpr float k_finder_width = 460.0f;
constexpr float k_finder_min_height = 120.0f;
constexpr float k_finder_max_height = 380.0f;
// Two lines per row: the label, then where it lives. The height is a constant so nothing measures text per frame.
constexpr float k_result_height = 34.0f;
// The query field lives in the footer bar now: it grows out of the glyph, right edge pinned inside the bar, left edge
// travelling left, a bar-height plate with rounded corners.
constexpr float k_query_width = 200.0f;
constexpr float k_query_height = 20.0f;
constexpr float k_query_rounding = 4.0f;
constexpr float k_query_text_size = 12.5f;
constexpr float k_query_pad_x = 7.0f;
constexpr float k_query_right_inset = 10.0f;
constexpr float k_query_anim_time = 0.22f;
constexpr float k_query_clear_width = 16.0f;
// Footer bar height and glyph size, kept in step with the Astral footer strip in astral/menu.cpp.
constexpr float k_finder_bar_height = 26.0f;
constexpr float k_query_icon_gap = 16.0f;
constexpr float k_query_icon_hit = 30.0f;
// Air between the field's top edge and the list's bottom edge.
constexpr float k_finder_gap_above = 8.0f;
constexpr float k_window_pad = 10.0f;
constexpr float k_header_height = 18.0f;
constexpr float k_header_gap = 6.0f;
// Height kept for the empty-query hint and the starting words, so the list opens to a size before it has rows.
constexpr float k_hint_height = 96.0f;
// The list is a scrolling table: past thirty rows nobody reads, they scroll.
constexpr int k_max_results = 30;
constexpr float k_result_icon_size = 15.0f;
constexpr float k_result_text_x = 30.0f;
// Icons cost a glyph draw per row; this is the one switch that turns them off if a weak machine ever drops a frame.
constexpr bool k_result_icons = true;
// Seconds the open animation takes to settle; the list slides up a few pixels while it fades in.
constexpr float k_finder_anim_time = 0.10f;
constexpr float k_finder_slide = 8.0f;
// The caret soft-blinks: bright where a keystroke left it, dim but still visible at the far end of the cycle.
constexpr float k_caret_period = 1.1f;
constexpr float k_caret_min_alpha = 0.25f;
constexpr float k_caret_width = 1.0f;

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
// "Enable Walk Bot". Two letters is the floor, otherwise the match means nothing.
[[nodiscard]] bool subsequence(const std::string_view haystack, const std::string& needle)
{
    if (needle.size() < 2 || needle.size() > haystack.size())
        return false;
    std::size_t at = 0;
    for (const char value : haystack)
    {
        if (value == needle[at] && ++at == needle.size())
            return true;
    }
    return false;
}

[[nodiscard]] bool matches(const control_index::entry& item, const std::string& needle)
{
    if (needle.empty())
        return true;
    const auto label = normalized(item.label);
    const auto extra = normalized(control_index::alias(item.label));
    return contains_text(label, needle) || contains_text(normalized(item.section), needle) ||
           contains_text(normalized(item.page), needle) || contains_text(normalized(item.subtab), needle) ||
           contains_text(extra, needle) || subsequence(label, needle) || subsequence(extra, needle);
}

// Exact label, label prefix, label substring, then the alias table on its own (exact word, word prefix, substring),
// then a hit on the section or the page, and last a near miss. Results keep the page order inside a rank, so the same
// query always lists the same way.
[[nodiscard]] int rank(const control_index::entry& item, const std::string& needle)
{
    if (needle.empty())
        return 2;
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
    if (subsequence(label, needle) || subsequence(normalized(extra), needle))
        return 7;
    return 6;
}

[[nodiscard]] std::string location(const control_index::entry& item)
{
    auto text = std::string{item.page};
    if (!item.subtab.empty())
    {
        text += " › ";
        text += item.subtab;
    }
    if (!item.section.empty())
    {
        text += " › ";
        text += item.section;
    }
    return text;
}

struct match_t
{
    const control_index::entry* item{};
    int score{};
    int page_first{};
    int order{};
};

// Where a query lit up a label, in the label's own characters: [begin, end). Empty when nothing matched.
struct span_t
{
    int begin{-1};
    int end{-1};
};

// The needle is found against the normalized label, so "bunnyhop" matches "Bunny Hop". This walks the label once more
// with the same normalizing rules and carries the positions back, so the letters drawn in the accent colour are the
// ones that were actually compared.
[[nodiscard]] span_t highlight_span(const std::string_view label, const std::string& needle)
{
    if (needle.empty())
        return {};
    auto positions = std::vector<int>{};
    auto flat = std::string{};
    for (int index = 0; index < static_cast<int>(label.size()); ++index)
    {
        const auto value = label[static_cast<std::size_t>(index)];
        if (value == ' ' || value == '-' || value == '_')
            continue;
        flat.push_back(lower_char(value));
        positions.push_back(index);
    }
    const auto at = flat.find(needle);
    if (at != std::string::npos)
        return {positions[at], positions[at + needle.size() - 1] + 1};
    // A near miss has no run to light up: light the letters that were found instead.
    auto first = -1;
    auto last = -1;
    auto cursor = std::size_t{};
    for (std::size_t index = 0; index < flat.size(); ++index)
    {
        if (flat[index] != needle[cursor])
            continue;
        if (first < 0)
            first = static_cast<int>(index);
        last = static_cast<int>(index);
        if (++cursor == needle.size())
            break;
    }
    if (first < 0 || cursor != needle.size())
        return {};
    return {positions[static_cast<std::size_t>(first)], positions[static_cast<std::size_t>(last)] + 1};
}

// The page's own glyph, the same one its tab wears, so a row can be placed at a glance.
[[nodiscard]] astral::icon_id page_icon(const std::string_view page)
{
    static constexpr astral::icon_id icons[]{astral::icon_id::mouse, astral::icon_id::crosshair, astral::icon_id::eye,
        astral::icon_id::person, astral::icon_id::lightning, astral::icon_id::gear, astral::icon_id::list};
    static constexpr const char* names[]{"Aimbot", "Triggerbot", "Visuals", "Walk Bot", "Automation", "Misc", "Configs"};
    for (int index = 0; index < k_page_count; ++index)
    {
        if (page == names[index])
            return icons[index];
    }
    return astral::icon_id::list;
}

// A short tag in front of the location, so a page or a section hit is not mistaken for a control that does not exist.
[[nodiscard]] const char* kind_tag(const control_index::level kind)
{
    switch (kind)
    {
    case control_index::level::page: return "page";
    case control_index::level::subtab: return "tab";
    case control_index::level::section: return "section";
    case control_index::level::dynamic: return "live";
    default: return "control";
    }
}
} // namespace

void menu_t::open_finder()
{
    m_finder_open = true;
    m_finder_focus_pending = true;
    m_finder_select_all = false;
    m_finder_selection = 0;
    m_finder_query[0] = '\0';
    // Rows that are not on the page right now only record while the finder is up; the index drops that work again when
    // it closes, so a closed finder costs nothing per frame.
    control_index::set_recording(true);
}

void menu_t::close_finder()
{
    // Collapsing keeps the field on screen for the length of its reverse animation, so only the open state, the query
    // and the index recording end here; the footer draws the field out on its own.
    m_finder_open = false;
    m_finder_query[0] = '\0';
    m_finder_selection = 0;
    m_finder_focus_pending = false;
    m_finder_select_all = false;
    control_index::set_recording(false);
}

void menu_t::jump_to(const control_index::entry& item)
{
    // A stale or hand-made entry lands on the footer notice instead of switching the menu to nothing.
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
    {
        m_notice_until = ImGui::GetTime() + 2.5;
        return;
    }
    const auto& subtab = item.subtab;
    if (m_page != target_page)
    {
        reset_content_animation();
        m_page = target_page;
    }
    // Only Aimbot and Triggerbot carry the weapon subtab; "Global" is the page without one. The bound is i + 1 < count:
    // reading k_weapon_groups[i + 1] on the last iteration runs one past the array and compares through whatever
    // pointer follows it.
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
    close_finder();
    // The row draws from the next frame with this id pending: it scrolls itself into view and wears the ring for a
    // moment. If no row takes it, the shell reports that instead of leaving the id waiting forever. Content inside a
    // popup highlights the row that owns it and asks that row to open its popup, since the popup cannot open itself.
    switch (item.kind)
    {
    case control_index::level::control:
        control_index::focus(item.owner_id != 0 ? item.owner_id : item.id);
        if (item.owner_id != 0)
            control_index::request_popup(item.owner_id);
        m_reveal_frames = 0;
        break;
    case control_index::level::section: control_index::focus(item.id); m_reveal_frames = 0; break;
    default:
        // A tab or runtime content has nothing on the page to mark: the switch itself is the answer.
        m_reveal_frames = -1;
        break;
    }
}

void menu_t::draw_finder_field()
{
    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;
    auto* draw = ImGui::GetWindowDrawList();

    const auto delta = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    m_finder_field_anim =
        std::clamp(m_finder_field_anim + (m_finder_open ? 1.0f : -1.0f) * delta / k_query_anim_time, 0.0f, 1.0f);
    // Ease-out: the plate leaves the glyph quickly and settles, so opening and closing read as one movement rather
    // than a linear wipe.
    const auto grow = 1.0f - std::pow(1.0f - m_finder_field_anim, 3.0f);

    // Right edge pinned inside the bar, left edge travelling: the glyph rides the left edge so icon and field never
    // cross. Collapsed, the glyph sits exactly where the footer strip always put it.
    const auto bar_center = g_menu_max.y - k_finder_bar_height * 0.5f;
    const auto right = g_menu_max.x - k_query_right_inset;
    m_finder_field_min = ImVec2{right - k_query_width * grow, bar_center - k_query_height * 0.5f};
    m_finder_field_max = ImVec2{right, bar_center + k_query_height * 0.5f};
    const auto icon_center = ImVec2{m_finder_field_min.x - k_query_icon_gap, bar_center};
    m_finder_icon_min = ImVec2{icon_center.x - k_query_icon_hit * 0.5f, g_menu_max.y - k_finder_bar_height};
    m_finder_icon_max = ImVec2{icon_center.x + k_query_icon_hit * 0.5f, g_menu_max.y};

    // The glyph keeps the footer's eased taper (rest 0.45, hover 0.7, press 1) and stays brightest while the finder is
    // up, so the corner reads as one control in both states.
    ImGui::SetCursorScreenPos(m_finder_icon_min);
    ImGui::InvisibleButton("##footer_search",
                           ImVec2{m_finder_icon_max.x - m_finder_icon_min.x, m_finder_icon_max.y - m_finder_icon_min.y});
    const auto icon_hover = ImGui::IsItemHovered();
    const auto icon_target = ImGui::IsItemActive() ? 1.0f : icon_hover ? 0.7f : (m_finder_open ? 1.0f : 0.45f);
    auto* storage = ImGui::GetStateStorage();
    const auto alpha_id = ImGui::GetID("##footer_search_alpha");
    const auto alpha_held = storage->GetFloat(alpha_id, icon_target);
    const auto icon_alpha = alpha_held + (icon_target - alpha_held) * (1.0f - std::exp(-delta * 14.0f));
    storage->SetFloat(alpha_id, icon_alpha);
    if (icon_hover)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!m_finder_open)
            ImGui::SetTooltip("%s", render::localization::tr("Search"));
    }
    // The glyph toggles: opening grows the field out of it, a second click folds the field and its query away.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        if (m_finder_open)
            close_finder();
        else
            open_finder();
    }

    // The plate is drawn here instead of left to InputText so its edges land exactly on the animated rect; the fill is
    // the menu's own input colour, which is a little lighter than the bar.
    if (m_finder_field_anim > 0.0f)
        draw->AddRectFilled(m_finder_field_min, m_finder_field_max, packed(pal.frame), k_query_rounding);

    if (m_finder_open && m_finder_field_anim > 0.0f)
    {
        auto* font = context.fonts.bold != nullptr ? context.fonts.bold : context.fonts.regular;
        // Ctrl+F pressed while the finder is up re-focuses the field with its text selected, so typing starts over.
        if (m_finder_focus_pending)
        {
            ImGui::SetKeyboardFocusHere();
            m_finder_focus_pending = false;
            // The caret starts its blink bright at the focus, not wherever the last keystroke left it.
            m_finder_typed_at = ImGui::GetTime();
        }        auto flags = ImGuiInputTextFlags{0};
        if (m_finder_select_all)
            flags |= ImGuiInputTextFlags_AutoSelectAll;
        const auto clear_shown = m_finder_query[0] != '\0';
        ImGui::SetCursorScreenPos(m_finder_field_min);
        ImGui::SetNextItemWidth(m_finder_field_max.x - m_finder_field_min.x -
                                (clear_shown ? k_query_clear_width + 4.0f : 0.0f));
        ImGui::PushFont(font, k_query_text_size);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            ImVec2{k_query_pad_x, (k_query_height - k_query_text_size) * 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, k_query_rounding);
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
        // No hint: the footer glyph and its tooltip are the placeholder.
        ImGui::InputText("##finder_query", m_finder_query, sizeof(m_finder_query), flags);
        const auto edited = ImGui::IsItemEdited();
        const auto active = ImGui::IsItemActive();
        const auto field_item_min = ImGui::GetItemRectMin();
        const auto field_item_max = ImGui::GetItemRectMax();
        const auto text_start = field_item_min.x + ImGui::GetStyle().FramePadding.x;
        // Own caret: thin, drawn at the same offset ImGui draws the text from, and it fades to faint rather than
        // clicking off, so the eye keeps its place while typing.
        if (active && font != nullptr)
        {
            if (ImGui::IsItemActivated())
                m_finder_typed_at = ImGui::GetTime();
            if (auto* state = ImGui::GetInputTextState(ImGui::GetItemID()))
            {
                const auto length = static_cast<int>(std::strlen(m_finder_query));
                const auto caret = std::clamp(state->GetCursorPos(), 0, length);
                const auto prefix = font->CalcTextSizeA(k_query_text_size, FLT_MAX, 0.0f, m_finder_query,
                                                        m_finder_query + caret).x;
                const auto caret_x = std::floor(text_start - state->Scroll.x + prefix);
                const auto phase =
                    static_cast<float>(ImGui::GetTime() - m_finder_typed_at) * 6.2831853f / k_caret_period;
                const auto caret_alpha = k_caret_min_alpha + (1.0f - k_caret_min_alpha) * (0.5f + 0.5f * std::cos(phase));
                draw->PushClipRect(ImVec2{field_item_min.x + 3.0f, m_finder_field_min.y},
                                   ImVec2{field_item_max.x - 2.0f, m_finder_field_max.y}, true);
                draw->AddRectFilled(ImVec2{caret_x, m_finder_field_min.y + 4.0f},
                                    ImVec2{caret_x + k_caret_width, m_finder_field_max.y - 4.0f},
                                    IM_COL32(255, 255, 255, static_cast<int>(255.0f * caret_alpha)));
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
            m_finder_typed_at = ImGui::GetTime();
        }
        // The clear button owns the right end of the plate, so the text box stops short of it when there is text.
        if (clear_shown)
        {
            const auto clear_min = ImVec2{m_finder_field_max.x - k_query_clear_width - 2.0f, m_finder_field_min.y};
            ImGui::SetCursorScreenPos(clear_min);
            ImGui::InvisibleButton("##finder_clear", ImVec2{k_query_clear_width, k_query_height});
            const auto clear_hover = ImGui::IsItemHovered();
            if (clear_hover)
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            {
                m_finder_query[0] = '\0';
                m_finder_selection = 0;
                m_finder_typed_at = ImGui::GetTime();
                m_finder_focus_pending = true;
            }
            if (context.fonts.regular != nullptr)
                astral::draw::text_cap_centered(
                    draw, context.fonts.regular, 11.0f, clear_min.x + k_query_clear_width * 0.5f,
                    m_finder_field_min.y + k_query_height * 0.5f, packed(clear_hover ? pal.text : pal.text_dim), "×");
        }
    }

    context.icons.draw(draw, astral::icon_id::search, icon_center,
                       IM_COL32(255, 255, 255, static_cast<int>(255.0f * icon_alpha)));
}

void menu_t::draw_finder(const float display_width, const float display_height)
{
    (void)display_width;
    (void)display_height;
    // The popup keeps drawing for the length of the fade after it closes; only then does it cost nothing again.
    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;

    // Anchored to the field: right edge on the field's, bottom edge just above it, so the field and the glyph stay
    // visible while the list is open. It eases up into place on open and settles back down on close.
    const auto live = m_finder_open;
    const auto delta = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    m_finder_anim = std::clamp(m_finder_anim + (live ? 1.0f : -1.0f) * delta / k_finder_anim_time, 0.0f, 1.0f);
    if (!live && m_finder_anim <= 0.0f)
    {
        control_index::set_recording(false);
        return;
    }
    const auto ease = m_finder_anim * m_finder_anim * (3.0f - 2.0f * m_finder_anim);

    // The matches are settled before the window exists: the list's height follows the row count, so no row is ever
    // clipped by a size that was picked before the table was known.
    const auto needle = normalized(m_finder_query);
    // The page the menu is on wins ties, and with an empty field it wins outright: the first rows then answer "what can
    // I touch here" before offering the rest of the menu.
    const auto* current_page = k_page_names[m_page];
    auto found = std::vector<match_t>{};
    auto order = 0;
    for (const auto& item : control_index::entries())
    {
        if (!matches(item, needle))
            continue;
        // A page or tab hit is a fallback: it only switches where you are, so it never outranks a real control.
        const auto fallback = item.kind == control_index::level::page || item.kind == control_index::level::subtab ? 8 : 0;
        const auto here = item.page == current_page ? 0 : 1;
        found.push_back({&item, fallback + (needle.empty() ? 0 : rank(item, needle)), here, order++});
    }
    std::stable_sort(found.begin(), found.end(), [&needle](const match_t& left, const match_t& right) {
        // With no text typed, "same page first" is the only ordering there is.
        if (needle.empty())
            return left.page_first < right.page_first;
        if (left.score != right.score)
            return left.score < right.score;
        if (left.page_first != right.page_first)
            return left.page_first < right.page_first;
        return left.order < right.order;
    });
    const auto matched = static_cast<int>(found.size());
    if (found.size() > static_cast<std::size_t>(k_max_results))
        found.resize(static_cast<std::size_t>(k_max_results));
    const auto count = static_cast<int>(found.size());

    // Right edge on the field's, bottom edge above it, so the field stays visible while the list is open. The list is
    // only as tall as its rows, capped, and never taller than the room above the field: past that it scrolls.
    const auto row_height = needle.empty() ? k_hint_height : static_cast<float>(count) * k_result_height;
    auto height = k_window_pad * 2.0f + k_header_height + k_header_gap + row_height;
    height = std::clamp(height, k_finder_min_height, k_finder_max_height);
    height =
        std::max(std::min(height, m_finder_field_min.y - k_finder_gap_above - g_menu_min.y - k_window_pad), 72.0f);
    // Closing clears the query, which would otherwise resize the panel to the hint height on its way out; the last
    // open height is kept so the fade is a fade and not a snap.
    if (live)
        m_finder_height = height;
    else
        height = m_finder_height;
    const auto width = std::min(k_finder_width, m_finder_field_max.x - g_menu_min.x - 12.0f);
    const auto anchor =
        ImVec2{m_finder_field_max.x, m_finder_field_min.y - k_finder_gap_above + (1.0f - ease) * k_finder_slide};
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Always, ImVec2{1.0f, 1.0f});
    ImGui::SetNextWindowBgAlpha(ease);
    ImGui::SetNextWindowSize({width, height}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{10.0f, 10.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{6.0f, 6.0f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, packed(pal.popup));
    ImGui::PushStyleColor(ImGuiCol_Border, packed(pal.popup_border));
    ImGui::PushStyleColor(ImGuiCol_Text, packed(pal.text));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, packed(pal.frame));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, packed(pal.accent));
    ImGui::Begin("##control_finder", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // The menu behind is dimmed by four rectangles around the finder rather than one over it, so the finder's own
    // surface is never painted over.
    {
        auto* dim = ImGui::GetWindowDrawList();
        // The dim rides the same curve as the popup, so the menu brightens back while the finder fades out.
        const auto dim_color = ImGui::GetColorU32(ImVec4{0.0f, 0.0f, 0.0f, 0.45f * ease});
        const auto win_min = ImGui::GetWindowPos();
        const auto win_max = win_min + ImGui::GetWindowSize();
        dim->AddRectFilled(g_menu_min, {g_menu_max.x, win_min.y}, dim_color);
        dim->AddRectFilled({g_menu_min.x, win_max.y}, g_menu_max, dim_color);
        dim->AddRectFilled({g_menu_min.x, win_min.y}, {win_min.x, win_max.y}, dim_color);
        dim->AddRectFilled({win_max.x, win_min.y}, {g_menu_max.x, win_max.y}, dim_color);
    }

    // Fading out: the panel keeps its place and draws no rows, so closing does not flash the empty-query hint on its way
    // out. Everything below only runs while the finder is open.
    if (!live)
    {
        ImGui::End();
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(4);
        return;
    }

    auto moved = false;
    m_finder_selection = count == 0 ? 0 : std::clamp(m_finder_selection, 0, count - 1);
    if (count > 0)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true))
        {
            m_finder_selection = (m_finder_selection + 1) % count;
            moved = true;
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))
        {
            m_finder_selection = (m_finder_selection + count - 1) % count;
            moved = true;
        }
    }

    // The count says how much of this is the whole answer: the table stops at k_max_results rows and scrolls.
    ImGui::PushStyleColor(ImGuiCol_Text, packed(pal.text_dim));
    if (needle.empty())
        ImGui::TextUnformatted(render::localization::tr("Every control in the menu, one list"));
    else if (matched == 0)
        ImGui::TextUnformatted(render::localization::tr("Nothing found · try a shorter word"));
    else
    {
        auto line = std::string{std::to_string(count)};
        line += count == matched ? std::string{" results"} : " of " + std::to_string(matched);
        ImGui::TextUnformatted(line.c_str());
    }
    ImGui::PopStyleColor();

    // The list is the only content left in the window: the field lives in the footer, so it takes the rest of the
    // height and scrolls beyond it.
    const auto list_height = ImGui::GetContentRegionAvail().y;
    // The jump is copied by value and applied after the popup closes: switching pages while the list that produced the
    // click is still being read would rebuild the index and the layout under it.
    auto pending = control_index::entry{};
    auto jump_pending = false;
    auto took_suggestion = false;
    ImGui::BeginChild("##finder_results", {0.0f, list_height}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    if (needle.empty())
    {
        // An empty field answers with a hint and a few starting words instead of a wall of rows.
        ImGui::PushStyleColor(ImGuiCol_Text, packed(pal.text_dim));
        ImGui::TextWrapped(render::localization::tr("Type a control, a page or a section. Try:"));
        ImGui::PopStyleColor();
        ImGui::Spacing();
        static constexpr const char* k_suggestions[]{"aimbot", "trigger", "walk bot", "visuals", "config", "fov"};
        for (const auto* word : k_suggestions)
        {
            ImGui::PushID(word);
            if (live && ImGui::SmallButton(word))
            {
                std::snprintf(m_finder_query, sizeof(m_finder_query), "%s", word);
                m_finder_focus_pending = true;
                m_finder_selection = 0;
                took_suggestion = true;
            }
            ImGui::SameLine();
            ImGui::PopID();
        }
        ImGui::NewLine();
    }
    const auto& icons = context.icons;
    for (int index = 0; index < count && !jump_pending && !took_suggestion && !needle.empty(); ++index)
    {
        const auto* item = found[static_cast<std::size_t>(index)].item;
        const auto row_size = ImVec2{ImGui::GetContentRegionAvail().x, k_result_height};
        const auto row_min = ImGui::GetCursorScreenPos();
        auto hovered = false;
        auto clicked = false;
        if (live)
        {
            ImGui::PushID(index);
            ImGui::InvisibleButton("##finder_result", row_size);
            hovered = ImGui::IsItemHovered();
            clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
            ImGui::PopID();
        }
        else
        {
            // Only fading out here: the rows keep their shape but take no input.
            ImGui::Dummy(row_size);
        }

        // The mouse takes the selection only while it is actually moving, so a parked cursor cannot fight the arrows.
        const auto& mouse_delta = ImGui::GetIO().MouseDelta;
        if (hovered && (mouse_delta.x != 0.0f || mouse_delta.y != 0.0f))
            m_finder_selection = index;
        const auto selected = index == m_finder_selection;
        const auto row_max = row_min + row_size;
        auto* draw = ImGui::GetWindowDrawList();
        if (selected)
        {
            draw->AddRectFilled(row_min, row_max, packed(pal.frame), 4.0f);
            // A 2 px accent edge marks where the keyboard is, the same cue the sliders use.
            draw->AddRectFilled(row_min + ImVec2{0.0f, 5.0f}, ImVec2{row_min.x + 2.0f, row_max.y - 5.0f},
                                packed(pal.accent), 1.0f);
        }

        draw->PushClipRect(row_min + ImVec2{8.0f, 0.0f}, row_max - ImVec2{8.0f, 0.0f}, true);
        // The page's own glyph, the one its tab wears, places the row at a glance before the label is read.
        const auto icon = page_icon(item->page);
        if (k_result_icons && icons.has(icon))
            icons.draw(draw, icon, {row_min.x + k_result_icon_size * 0.5f + 8.0f, row_min.y + k_result_height * 0.5f},
                       packed(selected ? pal.text : pal.text_dim));
        auto* font = ImGui::GetFont();
        const auto size = ImGui::GetFontSize() - 0.5f;
        const auto label_x = row_min.x + k_result_text_x;
        const auto* label_text = render::localization::tr(item->label.c_str());
        const auto label_colour = packed(item->locked ? pal.text_dim : (selected ? pal.text : pal.text_soft));
        // Light the letters the query compared, but only when the drawn text is the indexed label: a translated label
        // has its own characters and a span into the English one would land on the wrong letters.
        const auto same_text = std::string_view{label_text} == std::string_view{item->label};
        const auto span = same_text ? highlight_span(item->label, needle) : span_t{};
        const auto label_y = row_min.y + 3.0f;
        if (span.begin < 0 || span.end <= span.begin)
        {
            draw->AddText(font, size, {label_x, label_y}, label_colour, label_text);
        }
        else
        {
            const auto text = std::string_view{label_text};
            const auto begin = static_cast<std::size_t>(span.begin);
            const auto end = static_cast<std::size_t>(span.end);
            const auto before = std::string{text.substr(0, begin)};
            const auto hit = std::string{text.substr(begin, end - begin)};
            const auto after = std::string{text.substr(end)};
            auto at = ImVec2{label_x, label_y};
            if (!before.empty())
            {
                draw->AddText(font, size, at, label_colour, before.c_str());
                at.x += font->CalcTextSizeA(size, 1.0e30f, 0.0f, before.c_str()).x;
            }
            draw->AddText(font, size, at, packed(pal.accent), hit.c_str());
            at.x += font->CalcTextSizeA(size, 1.0e30f, 0.0f, hit.c_str()).x;
            if (!after.empty())
                draw->AddText(font, size, at, label_colour, after.c_str());
        }

        // Second line: the kind of hit, then the path there, so a page or section hit is never taken for a control.
        const auto small = size - 3.0f;
        const auto detail_y = label_y + size + 2.0f;
        auto detail_x = label_x;
        const auto tag = std::string{kind_tag(item->kind)};
        draw->AddText(font, small, {detail_x, detail_y}, packed(pal.text_soft), tag.c_str());
        detail_x += font->CalcTextSizeA(small, 1.0e30f, 0.0f, tag.c_str()).x + 6.0f;
        const auto detail = location(*item);
        // The badge owns the right end of a locked row, so the path stops just short of it.
        const auto badge_room = item->locked ? 56.0f : 0.0f;
        draw->PushClipRect(ImVec2{detail_x, row_min.y}, ImVec2{row_max.x - 8.0f - badge_room, row_max.y}, true);
        draw->AddText(font, small, {detail_x, detail_y}, packed(pal.text_dim), detail.c_str());
        draw->PopClipRect();

        // A locked row is still listed and still revealed: the finder shows the control, it never turns it on.
        if (item->locked)
        {
            const auto badge_text = std::string{render::localization::tr("locked")};
            const auto badge_font = small - 1.0f;
            const auto badge_size = font->CalcTextSizeA(badge_font, 1.0e30f, 0.0f, badge_text.c_str());
            const auto badge_min =
                ImVec2{row_max.x - 8.0f - badge_size.x - 8.0f, row_min.y + k_result_height * 0.5f - 7.0f};
            const auto badge_max = ImVec2{row_max.x - 8.0f, badge_min.y + 14.0f};
            draw->AddRect(badge_min, badge_max, packed(pal.text_dim), 3.0f);
            draw->AddText(font, badge_font, {badge_min.x + 4.0f, badge_min.y + (14.0f - badge_font) * 0.5f},
                          packed(pal.text_dim), badge_text.c_str());
        }
        draw->PopClipRect();

        if (moved && selected)
            ImGui::SetScrollHereY(0.5f);
        if (clicked)
        {
            pending = *item;
            jump_pending = true;
        }
    }
    ImGui::EndChild();

    // The field is in the footer now, so the popup holds nothing but the list. Esc collapses it; the query is cleared
    // with it, so a mistyped query costs one key.
    if (!jump_pending && !took_suggestion && live && count > 0 &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
    {
        pending = *found[static_cast<std::size_t>(m_finder_selection)].item;
        jump_pending = true;
    }
    else if (!jump_pending && live && ImGui::IsKeyPressed(ImGuiKey_Escape))
        close_finder();

    const auto over_finder = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::End();
    // A click anywhere but the field, its glyph and this list collapses the finder. The glyph toggles it itself, so its
    // hit area is left out: opening it there must not read as a click outside on the same frame.
    if (m_finder_open && !jump_pending && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !over_finder &&
        !ImGui::IsMouseHoveringRect(m_finder_field_min, m_finder_field_max) &&
        !ImGui::IsMouseHoveringRect(m_finder_icon_min, m_finder_icon_max))
    {
        close_finder();
    }
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(4);

    if (jump_pending)
        jump_to(pending);
}
} // namespace ui
