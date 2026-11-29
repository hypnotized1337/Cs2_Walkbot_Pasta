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
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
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
// Results: one line each, label then where it lives, the whole list hanging above the field.
constexpr float k_list_width = 360.0f;
constexpr float k_list_gap = 8.0f;
constexpr float k_row_height = 26.0f;
constexpr float k_list_pad = 8.0f;
constexpr int k_rows_visible = 10;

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
        return false;
    const auto label = normalized(item.label);
    const auto extra = normalized(control_index::alias(item.label));
    return contains_text(label, needle) || contains_text(normalized(item.section), needle) ||
           contains_text(normalized(item.page), needle) || contains_text(normalized(item.subtab), needle) ||
           contains_text(extra, needle) || subsequence(label, needle) || subsequence(extra, needle);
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
    if (subsequence(label, needle) || subsequence(normalized(extra), needle))
        return 7;
    return 6;
}

[[nodiscard]] std::string location(const control_index::entry& item)
{
    auto text = std::string{item.page};
    if (!item.subtab.empty())
    {
        text += " \xE2\x80\xBA ";
        text += item.subtab;
    }
    if (!item.section.empty())
    {
        text += " \xE2\x80\xBA ";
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
    m_finder_select_all = false;
    m_finder_selection = 0;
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
            ImGui::SetTooltip("%s", render::localization::tr("Search"));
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

    if (m_finder_field_anim <= 0.0f)
        return;

    // The plate's fill is the clip's lighter tone, a step above the footer strip; nothing else is drawn in it.
    draw->AddRectFilled(m_finder_field_min, m_finder_field_max, packed(pal.dropdown), k_field_rounding);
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
    ImGui::SetNextItemWidth(k_field_width);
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
        m_finder_typed_at = ImGui::GetTime();
    }
}

void menu_t::draw_finder(const float display_width, const float display_height)
{
    (void)display_width;
    (void)display_height;
    if (!m_finder_open || m_finder_query[0] == '\0')
        return;
    const auto& context = astral::widgets::get();
    const auto& pal = context.pal;

    // The matches are settled before the window exists: the window's height follows the row count.
    const auto needle = normalized(m_finder_query);
    auto found = std::vector<match_t>{};
    const auto here = k_page_names[m_page];
    auto order = 0;
    for (const auto& item : control_index::entries())
    {
        if (!matches(item, needle))
            continue;
        // A page or tab hit is a fallback: it only switches where you are, so it never outranks a real control.
        const auto fallback = item.kind == control_index::level::page || item.kind == control_index::level::subtab ? 8 : 0;
        found.push_back(
            {&item, fallback + rank(item, needle), item.page == here ? 0 : 1, order++});
    }
    std::stable_sort(found.begin(), found.end(), [](const match_t& left, const match_t& right) {
        if (left.score != right.score)
            return left.score < right.score;
        if (left.page_first != right.page_first)
            return left.page_first < right.page_first;
        return left.order < right.order;
    });
    const auto count = static_cast<int>(found.size());
    const auto shown = std::min(count, k_rows_visible);
    const auto rows = std::max(shown, 1);
    const auto width = std::min(k_list_width, m_finder_field_max.x - g_menu_min.x - 12.0f);
    const auto height = static_cast<float>(rows) * k_row_height + k_list_pad * 2.0f;

    ImGui::SetNextWindowPos(ImVec2{m_finder_field_max.x, m_finder_field_min.y - k_list_gap}, ImGuiCond_Always,
                            ImVec2{1.0f, 1.0f});
    ImGui::SetNextWindowSize({width, height}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{k_list_pad, k_list_pad});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, packed(pal.popup));
    ImGui::PushStyleColor(ImGuiCol_Border, packed(pal.popup_border));
    ImGui::PushStyleColor(ImGuiCol_Text, packed(pal.text));
    ImGui::Begin("##control_finder", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);

    auto* draw = ImGui::GetWindowDrawList();
    auto* font = context.fonts.bold != nullptr ? context.fonts.bold : context.fonts.regular;
    auto* regular = context.fonts.regular;
    if (count == 0)
    {
        const auto none = std::string{render::localization::tr("No results")};
        const auto at = ImGui::GetCursorScreenPos();
        if (regular != nullptr)
            draw->AddText(regular, 11.0f, ImVec2{at.x, at.y + (k_row_height - 11.0f) * 0.5f},
                          packed(pal.text_dim), none.c_str());
        ImGui::Dummy({0.0f, k_row_height});
    }
    else
    {
        const auto& io = ImGui::GetIO();
        const auto keyboard = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
        if (keyboard != 0)
            m_finder_selection = (std::clamp(m_finder_selection + keyboard, 0, count - 1) + count) % count;
        auto jump = false;
        if (font != nullptr)
        {
            for (int index = 0; index < count; ++index)
            {
                const auto& item = *found[static_cast<std::size_t>(index)].item;
                const auto row_min = ImGui::GetCursorScreenPos();
                const auto row_size = ImVec2{ImGui::GetContentRegionAvail().x, k_row_height};
                ImGui::PushID(index);
                ImGui::InvisibleButton("##finder_result", row_size);
                const auto hovered = ImGui::IsItemHovered();
                const auto clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                ImGui::PopID();
                // The mouse takes the selection only while it moves, so a parked cursor cannot fight the arrows.
                if (hovered && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f))
                    m_finder_selection = index;
                const auto selected = index == m_finder_selection;
                const auto row_max = row_min + row_size;
                if (selected)
                    draw->AddRectFilled(row_min, row_max, packed(pal.frame), 4.0f);
                draw->PushClipRect(row_min + ImVec2{8.0f, 0.0f}, row_max - ImVec2{8.0f, 0.0f}, true);
                const auto size = k_field_text_size;
                const auto text_y = row_min.y + (k_row_height - size) * 0.5f;
                const auto* label_text = render::localization::tr(item.label.c_str());
                const auto colour = packed(item.locked ? pal.text_dim : (selected ? pal.text : pal.text_soft));
                draw->AddText(font, size, ImVec2{row_min.x + 8.0f, text_y}, colour, label_text);
                const auto label_width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label_text).x;
                // Where the row lives, past the label: the path is the answer to "which page am I being sent to".
                const auto detail_x = row_min.x + 8.0f + label_width + 10.0f;
                if (detail_x < row_max.x - 16.0f)
                {
                    const auto detail = location(item);
                    draw->AddText(font, size - 1.5f, ImVec2{detail_x, text_y + 0.75f}, packed(pal.text_dim),
                                  detail.c_str());
                }
                draw->PopClipRect();
                if (keyboard != 0 && selected)
                    ImGui::SetScrollHereY(0.5f);
                if (clicked)
                {
                    m_finder_selection = index;
                    jump = true;
                    break;
                }
            }
        }
        const auto enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
        if (jump || enter)
        {
            const auto& item = *found[static_cast<std::size_t>(std::clamp(m_finder_selection, 0, count - 1))].item;
            const auto chosen = item;
            ImGui::End();
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(3);
            jump_to(chosen);
            return;
        }
    }

    const auto over_list = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
    // A click anywhere but the field or the glyph folds the finder and clears the query. The glyph toggles on its own,
    // so its hit area is left out: opening it must not read as outside. Esc is handled by the field, before ImGui's own
    // input reverts the text and swallows the key.
    if (m_finder_open && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !over_list &&
        !ImGui::IsMouseHoveringRect(m_finder_field_min, m_finder_field_max) &&
        !ImGui::IsMouseHoveringRect(m_finder_icon_min, m_finder_icon_max))
        close_finder();
}
} // namespace ui
