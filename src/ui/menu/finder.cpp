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
#include <string>
#include <string_view>
#include <vector>

namespace ui
{
using namespace ui::menu::detail;

namespace
{
constexpr float k_finder_width = 460.0f;
constexpr float k_finder_height = 262.0f;
constexpr float k_result_height = 22.0f;
constexpr float k_field_height = 26.0f;
constexpr float k_finder_footer_gap = 34.0f;
constexpr int k_max_results = 8;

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
} // namespace

void menu_t::open_finder()
{
    m_finder_open = true;
    m_finder_focus_pending = true;
    m_finder_selection = 0;
    m_finder_query[0] = '\0';
    // Rows that are not on the page right now only record while the finder is up; the index drops that work again when
    // it closes, so a closed finder costs nothing per frame.
    control_index::set_recording(true);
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
    m_finder_open = false;
    control_index::set_recording(false);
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

void menu_t::draw_finder(const float display_width, const float display_height)
{
    (void)display_width;
    (void)display_height;
    if (!m_finder_open)
    {
        control_index::set_recording(false);
        return;
    }

    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;

    // Anchored to the footer's right side, near the glyph that opens it, and above the footer so the bar stays visible.
    const auto anchor = ImVec2{g_menu_max.x - 14.0f, g_menu_max.y - k_finder_footer_gap};
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Always, ImVec2{1.0f, 1.0f});
    ImGui::SetNextWindowSize({k_finder_width, k_finder_height}, ImGuiCond_Always);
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
        const auto dim_color = ImGui::GetColorU32(ImVec4{0.0f, 0.0f, 0.0f, 0.45f});
        const auto win_min = ImGui::GetWindowPos();
        const auto win_max = win_min + ImGui::GetWindowSize();
        dim->AddRectFilled(g_menu_min, {g_menu_max.x, win_min.y}, dim_color);
        dim->AddRectFilled({g_menu_min.x, win_max.y}, g_menu_max, dim_color);
        dim->AddRectFilled({g_menu_min.x, win_min.y}, {win_min.x, win_max.y}, dim_color);
        dim->AddRectFilled({win_max.x, win_min.y}, {g_menu_max.x, win_max.y}, dim_color);
    }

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
    if (found.size() > static_cast<std::size_t>(k_max_results))
        found.resize(static_cast<std::size_t>(k_max_results));

    auto moved = false;
    const auto count = static_cast<int>(found.size());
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

    const auto list_height = ImGui::GetContentRegionAvail().y - k_field_height - ImGui::GetStyle().ItemSpacing.y;
    // The jump is copied by value and applied after the popup closes: switching pages while the list that produced the
    // click is still being read would rebuild the index and the layout under it.
    auto pending = control_index::entry{};
    auto jump_pending = false;
    ImGui::BeginChild("##finder_results", {0.0f, list_height}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    if (found.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, packed(pal.text_dim));
        ImGui::TextUnformatted(render::localization::tr("No matches"));
        ImGui::PopStyleColor();
    }
    for (int index = 0; index < count && !jump_pending; ++index)
    {
        const auto* item = found[static_cast<std::size_t>(index)].item;
        const auto row_size = ImVec2{ImGui::GetContentRegionAvail().x, k_result_height};
        const auto row_min = ImGui::GetCursorScreenPos();
        ImGui::PushID(index);
        ImGui::InvisibleButton("##finder_result", row_size);
        const auto hovered = ImGui::IsItemHovered();
        const auto clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::PopID();

        if (hovered)
            m_finder_selection = index;
        const auto selected = index == m_finder_selection;
        const auto row_max = row_min + row_size;
        auto* draw = ImGui::GetWindowDrawList();
        if (selected)
            draw->AddRectFilled(row_min, row_max, packed(pal.frame), 4.0f);

        draw->PushClipRect(row_min + ImVec2{8.0f, 0.0f}, row_max - ImVec2{8.0f, 0.0f}, true);
        auto* font = ImGui::GetFont();
        const auto size = ImGui::GetFontSize();
        const auto baseline = row_min.y + (k_result_height - size) * 0.5f;
        draw->AddText(font, size, {row_min.x + 8.0f, baseline},
                      packed(item->locked ? pal.text_dim : (selected ? pal.text : pal.text_soft)),
                      render::localization::tr(item->label.c_str()));
        // A locked row is still listed and still revealed: the finder shows the control, it never turns it on.
        auto trailing = location(*item);
        if (item->locked)
            trailing += " · locked";
        const auto trailing_size = font->CalcTextSizeA(size - 1.0f, 1.0e30f, 0.0f, trailing.c_str());
        draw->AddText(font, size - 1.0f, {row_max.x - 8.0f - trailing_size.x, baseline + 1.0f},
                      packed(pal.text_dim), trailing.c_str());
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

    // The field sits at the bottom of the popup, under the results, and takes the keyboard when the finder opens.
    if (m_finder_focus_pending)
    {
        ImGui::SetKeyboardFocusHere();
        m_finder_focus_pending = false;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##finder_query", render::localization::tr("Search controls"), m_finder_query,
                             sizeof(m_finder_query));

    if (!jump_pending && count > 0 && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
    {
        pending = *found[static_cast<std::size_t>(m_finder_selection)].item;
        jump_pending = true;
    }
    else if (!jump_pending && ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        m_finder_open = false;
        control_index::set_recording(false);
    }

    const auto over_finder = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::End();
    // A click elsewhere in the menu puts the finder away. The footer strip keeps its own hit area so the glyph that
    // opens the finder does not open and close it in the same frame.
    if (m_finder_open && !jump_pending && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !over_finder &&
        ImGui::GetIO().MousePos.y < g_menu_max.y - 26.0f)
    {
        m_finder_open = false;
        control_index::set_recording(false);
    }
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(4);

    if (jump_pending)
        jump_to(pending);
}
} // namespace ui
