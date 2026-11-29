#include <stdafx.hpp>
#include <ui/menu/control_index.hpp>
#include <imgui_internal.h>
#include <string>
#include <unordered_map>

namespace ui::control_index
{
namespace
{
struct alias_row
{
    const char* label;
    const char* extra;
};

// One table: labels that read well carry nothing, the rest are here. Matching also ignores spaces and hyphens, so
// "bhop", "bunnyhop" and "bunny hop" all land here. The labels must be the exact text a row is drawn with, because the
// lookup is by full label; a row that is renamed makes its alias row dead weight, never a wrong hit.
constexpr alias_row k_aliases[]{
    {"Enable Walk Bot", "walkbot walking bot path follow autowalk"},
    {"Routes", "path source random recorded recording"},
    {"Behaviour", "hunt enemies break obstacles turn camera stuck"},
    {"Enable Bunny Hop", "bhop bunnyhop hop auto jump"},
    {"Jump", "space bunny bhop hop"},
    {"Configs", "profiles settings save load config cfg preset"},
    {"FOV", "fov field of view aim cone"},
    {"Accent", "accent colour color theme tint"},
    {"DPI Scale", "scale size dpi interface ui zoom"},
    {"Chams Visible", "esp glow chams wallhack model"},
    {"Chams Occluded", "esp glow chams wallhack occluded"},
    {"Auto Scope", "scope scoped zoom sniper"},
    {"Auto Crouch", "crouch duck low"},
    {"Auto Knife", "knife melee stab"},
    {"Auto Weapon Switch", "weapon switch swap pick"},
    {"Aim Key", "aim aimbot key bind hold"},
    {"Auto Reload", "reload ammo magazine"},
    {"Bomb Info Panel", "bomb site timers plant defuse"},
    {"Buy Menu", "buy shop purchase menu"},
    {"Center Gap", "crosshair gap spacing spread"},
    {"Cube Edge Color", "impact cubes edge colour color"},
    {"Antialiasing", "antialiasing aa smooth lines"},
};

struct state_t
{
    std::string page;
    std::string subtab;
    std::vector<std::string> sections;
    std::vector<entry> rows;
    std::unordered_map<ImGuiID, std::size_t> by_id;

    std::string popup_owner;
    ImGuiID popup_owner_id = 0;
    ImGuiID last_row_id = 0;
    ImGuiID pending_popup = 0;

    ImGuiID focus_id = 0;
    ImGuiID ring_id = 0;
    double ring_start = 0.0;
    std::string reveal_section;

    bool recording = false;
    int probe_depth = 0;
};

state_t& state()
{
    static state_t s{};
    return s;
}

std::string context_key(const state_t& s, const char* tag, std::string_view label)
{
    auto key = std::string{"index|"};
    key += s.page;
    key += '|';
    key += s.subtab;
    key += '|';
    for (const auto& section : s.sections)
    {
        key += section;
        key += '|';
    }
    key += tag;
    key += '|';
    key += s.popup_owner;
    key += '|';
    key += label;
    return key;
}

ImGuiID make_id(const state_t& s, const char* tag, std::string_view label)
{
    const auto key = context_key(s, tag, label);
    return ImHashStr(key.c_str(), key.size(), 0);
}

entry& append(state_t& s, const ImGuiID id, std::string_view label, const level kind)
{
    const auto existing = s.by_id.find(id);
    if (existing != s.by_id.end())
    {
        auto& found = s.rows[existing->second];
        if (!s.probe_depth)
            found.from = source::live;
        return found;
    }
    auto item = entry{};
    item.id = id;
    item.page = s.page;
    item.subtab = s.subtab;
    item.section = s.sections.empty() ? std::string{} : s.sections.back();
    item.label = std::string{label};
    item.owner = s.popup_owner;
    item.owner_id = s.popup_owner_id;
    item.kind = kind;
    item.from = s.probe_depth ? source::probe : source::live;
    item.locked = (GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    s.rows.push_back(std::move(item));
    s.by_id.emplace(id, s.rows.size() - 1);
    return s.rows.back();
}

[[nodiscard]] bool wanted()
{
    const auto& s = state();
    return s.recording || s.probe_depth > 0 || s.focus_id != 0;
}
} // namespace

void begin_page(const std::string_view page, const std::string_view subtab)
{
    auto& s = state();
    s.page.assign(page);
    s.subtab.assign(subtab);
    s.sections.clear();
    s.popup_owner.clear();
    s.popup_owner_id = 0;
    // A reveal lasts exactly the frame its row is drawn in; the page opens with it cleared so the next frame cannot
    // scroll again under the player's own scrolling.
    s.reveal_section.clear();
    if (!wanted())
        return;
    append(s, make_id(s, "page", page), page, level::page);
    if (!subtab.empty())
        append(s, make_id(s, "subtab", subtab), subtab, level::subtab);
}

void set_subtab(const std::string_view subtab)
{
    auto& s = state();
    s.subtab.assign(subtab);
    if (wanted() && !subtab.empty())
        append(s, make_id(s, "subtab", subtab), subtab, level::subtab);
}

void end_page()
{
    auto& s = state();
    s.page.clear();
    s.subtab.clear();
    s.sections.clear();
    s.popup_owner.clear();
    s.popup_owner_id = 0;
}

void push_section(const std::string_view section)
{
    auto& s = state();
    if (s.page.empty())
        return;
    s.sections.emplace_back(section);
    if (wanted())
        append(s, make_id(s, "section", section), section, level::section);
}

void pop_section()
{
    auto& sections = state().sections;
    if (!sections.empty())
        sections.pop_back();
}

section_scope::section_scope(const std::string_view section)
{
    if (state().page.empty())
        return;
    push_section(section);
    pushed_ = true;
}

section_scope::~section_scope()
{
    if (pushed_ && !state().sections.empty())
        state().sections.pop_back();
}

popup_scope::popup_scope(const char* owner)
{
    auto& s = state();
    if (owner == nullptr || owner[0] == '\0')
        return;
    const auto owner_id = s.last_row_id;
    s.popup_owner.assign(owner);
    s.popup_owner_id = owner_id;
    pushed_ = true;
}

popup_scope::~popup_scope()
{
    if (!pushed_)
        return;
    auto& s = state();
    s.popup_owner.clear();
    s.popup_owner_id = 0;
}

ImGuiID record_row(const char* label, std::span<const std::string_view> popups)
{
    auto& s = state();
    // Rows that own a popup panel are ordinary visible rows and stay indexed. Content inside the popup itself is drawn
    // inside a popup window: it is indexed too, but only through popup_scope, which is what tells the finder whose
    // popup to open on the jump.
    if (s.popup_owner.empty())
    {
        for (auto* window = GImGui->CurrentWindow; window != nullptr; window = window->ParentWindow)
        {
            if ((window->Flags & ImGuiWindowFlags_Popup) != 0)
                return 0;
        }
    }
    (void)popups;
    if (label == nullptr || label[0] == '\0' || s.page.empty())
        return 0;
    if (!wanted())
        return 0;
    const auto id = make_id(s, "row", label);
    append(s, id, label, level::control);
    s.last_row_id = id;
    return id;
}

ImGuiID register_entry(const char* label)
{
    auto& s = state();
    if (label == nullptr || label[0] == '\0' || s.page.empty() || !wanted())
        return 0;
    const auto id = make_id(s, "reg", label);
    append(s, id, label, level::control);
    s.last_row_id = id;
    return id;
}

ImGuiID register_dynamic(const char* label)
{
    auto& s = state();
    if (label == nullptr || label[0] == '\0' || s.page.empty() || !wanted())
        return 0;
    const auto id = make_id(s, "dyn", label);
    append(s, id, label, level::dynamic);
    return id;
}

void request_popup(const ImGuiID owner_id)
{
    state().pending_popup = owner_id;
}

bool popup_requested()
{
    auto& s = state();
    if (s.pending_popup == 0 || s.pending_popup != s.last_row_id)
        return false;
    s.pending_popup = 0;
    return true;
}

std::span<const entry> entries()
{
    return state().rows;
}

void set_recording(const bool recording)
{
    state().recording = recording;
}

bool sampling()
{
    return state().recording;
}

probe_scope::probe_scope()
{
    ++state().probe_depth;
}

probe_scope::~probe_scope()
{
    if (state().probe_depth > 0)
        --state().probe_depth;
}

bool probing()
{
    return state().probe_depth > 0;
}

void focus(const ImGuiID id)
{
    state().focus_id = id;
}

bool consume_focus(const ImGuiID id)
{
    auto& s = state();
    if (s.focus_id == 0 || s.focus_id != id)
        return false;
    s.focus_id = 0;
    s.ring_id = id;
    s.ring_start = ImGui::GetTime();
    const auto it = s.by_id.find(id);
    s.reveal_section = it == s.by_id.end() ? std::string{} : s.rows[it->second].section;
    return true;
}

bool pending_focus()
{
    return state().focus_id != 0;
}

void clear_focus()
{
    state().focus_id = 0;
    state().pending_popup = 0;
}

float ring_alpha(const ImGuiID id)
{
    auto& s = state();
    if (s.ring_id == 0 || s.ring_id != id)
        return 0.0f;
    const auto elapsed = static_cast<float>(ImGui::GetTime() - s.ring_start);
    // One smooth pulse rather than three: eased in over 150 ms, held while the eye lands, faded out by 1.3 s. The
    // old cosine beat read as a flicker on a 144 Hz overlay and left the row twitching under the cursor.
    constexpr float k_in = 0.15f;
    constexpr float k_hold = 0.85f;
    constexpr float k_life = 1.3f;
    if (elapsed > k_life)
    {
        s.ring_id = 0;
        return 0.0f;
    }
    const auto smooth = [](const float t) { return t * t * (3.0f - 2.0f * t); };
    const auto rise = smooth(std::clamp(elapsed / k_in, 0.0f, 1.0f));
    const auto fall = smooth(std::clamp((k_life - elapsed) / (k_life - k_hold), 0.0f, 1.0f));
    return std::min(rise, fall);
}

std::string_view focus_section()
{
    return state().reveal_section;
}

ImGuiID section_id(const char* section)
{
    auto& s = state();
    if (section == nullptr || section[0] == '\0' || s.page.empty())
        return 0;
    return make_id(s, "section", section);
}

std::string_view alias(const std::string_view label)
{
    for (const auto& item : k_aliases)
    {
        if (label == item.label)
            return item.extra;
    }
    return {};
}
} // namespace ui::control_index
