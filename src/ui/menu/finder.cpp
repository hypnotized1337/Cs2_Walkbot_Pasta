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

[[nodiscard]] bool contains_ci(const std::string_view haystack, const std::string_view needle)
{
    if (needle.empty())
        return true;
    if (needle.size() > haystack.size())
        return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i)
    {
        std::size_t j = 0;
        for (; j < needle.size(); ++j)
        {
            if (lower_char(haystack[i + j]) != lower_char(needle[j]))
                break;
        }
        if (j == needle.size())
            return true;
    }
    return false;
}

[[nodiscard]] bool starts_with_ci(const std::string_view text, const std::string_view prefix)
{
    if (prefix.size() > text.size())
        return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
    {
        if (lower_char(text[i]) != lower_char(prefix[i]))
            return false;
    }
    return true;
}

[[nodiscard]] bool same_ci(const std::string_view text, const std::string_view other)
{
    return text.size() == other.size() && starts_with_ci(text, other);
}

[[nodiscard]] bool matches(const control_index::entry& item, const std::string_view query)
{
    if (query.empty() || contains_ci(item.label, query) || contains_ci(item.section, query) ||
        contains_ci(item.page, query) || contains_ci(item.subtab, query))
    {
        return true;
    }
    // Aliases are one space-separated string per label, so the words are tested separately: "recoil" and "control"
    // both find the same row, and so does the whole phrase.
    const auto extra = control_index::alias(item.label);
    if (contains_ci(extra, query))
        return true;
    std::size_t start = 0;
    while (start < extra.size())
    {
        auto end = extra.find(' ', start);
        if (end == std::string_view::npos)
            end = extra.size();
        if (contains_ci(extra.substr(start, end - start), query))
            return true;
        start = end + 1;
    }
    return false;
}

// Exact label, then label prefix, then label substring, then a match on a section or an alias only. Results keep the
// page order inside a rank, so the same query always lists the same way.
[[nodiscard]] int rank(const control_index::entry& item, const std::string_view query)
{
    if (query.empty())
        return 2;
    if (same_ci(item.label, query))
        return 0;
    if (starts_with_ci(item.label, query))
        return 1;
    if (contains_ci(item.label, query))
        return 2;
    return 3;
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

void menu_t::jump_to(const ImGuiID id, const std::string_view page, const std::string_view subtab)
{
    // A stale or hand-made id lands on the footer notice instead of switching the menu to nothing.
    auto target_page = -1;
    for (int i = 0; i < k_page_count; ++i)
    {
        if (page == k_page_names[i])
        {
            target_page = i;
            break;
        }
    }
    if (id == 0 || target_page < 0)
    {
        m_notice_until = ImGui::GetTime() + 2.5;
        return;
    }
    if (m_page != target_page)
    {
        reset_content_animation();
        m_page = target_page;
    }
    // Only Aimbot and Triggerbot carry the weapon subtab; "Global" is the page without one. The bound is i + 1 < count:
    // reading k_weapon_groups[i + 1] on the last iteration runs one past the array and compares through whatever
    // pointer follows it.
    m_weapon_group = -1;
    for (int i = 0; i + 1 < k_weapon_group_count; ++i)
    {
        if (subtab == k_weapon_groups[i + 1])
        {
            m_weapon_group = i;
            break;
        }
    }
    m_finder_open = false;
    control_index::set_recording(false);
    // The row draws from the next frame with this id pending: it scrolls itself into view and wears the ring for a
    // moment. If no row takes it, the shell reports that instead of leaving the id waiting forever.
    control_index::focus(id);
    m_reveal_frames = 0;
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

    const auto query = std::string_view{m_finder_query};
    auto found = std::vector<match_t>{};
    for (const auto& item : control_index::entries())
    {
        if (matches(item, query))
            found.push_back({&item, rank(item, query)});
    }
    std::stable_sort(found.begin(), found.end(), [](const match_t& left, const match_t& right) {
        return left.score < right.score;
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
        jump_to(pending.id, pending.page, pending.subtab);
}
} // namespace ui
