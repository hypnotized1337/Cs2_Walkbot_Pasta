#include <stdafx.hpp>
#include <ui/menu/control_index.hpp>
#include <imgui_internal.h>
#include <unordered_map>

namespace ui::control_index
{
namespace
{
struct state_t
{
    std::string page;
    std::string subtab;
    std::vector<std::string> sections;
    std::vector<entry> rows;
    std::unordered_map<ImGuiID, std::size_t> by_id;
    bool recording = false;
    int probe_depth = 0;
    ImGuiID focus_id = 0;
    ImGuiID ring_id = 0;
    double ring_start = 0.0;
    std::string reveal_section;
};

[[nodiscard]] state_t& state()
{
    static state_t instance;
    return instance;
}

[[nodiscard]] ImGuiID chain(const ImGuiID seed, const std::string_view text)
{
    return ImHashStr(text.data(), text.size(), seed);
}

[[nodiscard]] bool wanted()
{
    const auto& s = state();
    return s.recording || s.probe_depth > 0;
}

// Synonyms live here, keyed by the label every part of the menu already shows. The Walk Bot tooltip table's wording is
// the starting point: a term that reads naturally in its sentence is what a player is likely to type.
constexpr struct
{
    const char* label;
    const char* extra;
} k_aliases[]{
    {"Enable Walk Bot", "walkbot walking bot path follow"},
    {"Routes", "path source random recorded"},
    {"Behaviour", "hunt enemies break obstacles turn camera"},
    {"Hunt Enemies", "chase target fight"},
    {"Turn Camera", "look view aim direction"},
    {"Break Obstacles", "vents boards glass"},
    {"Own Aim", "aim aimbot hand lock"},
    {"Hand Speed", "speed sensitivity turn rate"},
    {"Smoothing", "smooth ease"},
    {"Jitter", "shake micro movement"},
    {"Reaction Time (ms)", "delay reaction latency"},
    {"Body If Lethal", "chest kill lethal"},
    {"Hitboxes", "hitbox head body limbs parts"},
    {"Multi-Point", "multipoint points"},
    {"Autofire (Triggerbot Settings)", "trigger autofire fire shoot"},
    {"Spray Mode (Beta)", "spray recoil hold trigger"},
    {"Rear Defense", "behind back flick"},
    {"Rear FOV", "cone angle"},
    {"React To Hits", "damage react turn"},
    {"Show Route", "draw path overlay"},
    {"Route Thickness", "width line"},
    {"Show Nav Mesh", "navmesh mesh draw"},
    {"Mesh Distance", "range mesh"},
    {"Recorded Routes", "records files list"},
    {"Record Route Key", "record bind hotkey"},
    {"Auto Crouch", "duck crouch"},
    {"Auto Scope", "scope sniper zoom"},
    {"Auto Bonus Weapon", "pickup bonus weapon grab"},
    {"Pickup Key", "pickup bind key"},
    {"Auto Knife", "knife melee stab"},
    {"Auto Health Shot", "medkit health inject heal"},
    {"Auto Weapon Switch", "swap switch weapon slot"},
    {"Auto Reload", "reload magazine ammo"},
    {"Auto Buy", "buy menu purchase preset"},
    {"Preset", "buy preset mode"},
    {"Enabled", "on off active"},
    {"Show Debug", "debug overlay"},
    {"Debug Log", "log file"},
    {"Configs", "profiles settings save load"},
    {"Enable Bunny Hop", "bhop bunnyhop hop auto jump"},
    {"Jump", "space bunny bhop hop"},
    {"Auto Fire", "autofire shoot shooter trigger"},
    {"Recoil Control", "rcs recoil spray control"},
    {"Aim Assist", "aim aimbot lock assist"},
    {"Visuals", "esp glow chams skeleton"},
    {"Watermark", "brand overlay text"},
    {"Menu Scale", "dpi scale size ui size"},
    {"Accent", "colour color theme tint"},
    {"Lua Scripts", "lua script api mod"},
    {"FOV", "field of view range cone"},
};

[[nodiscard]] float ring_window()
{
    return 2.2f;
}
} // namespace

void begin_page(const std::string_view page, const std::string_view subtab)
{
    auto& s = state();
    s.page.assign(page);
    s.subtab.assign(subtab);
    s.sections.clear();
    // A reveal lasts exactly the frame its row is drawn in; the page opens with it cleared so the next frame cannot
    // scroll again under the player's own scrolling.
    s.reveal_section.clear();
}

void set_subtab(const std::string_view subtab)
{
    state().subtab.assign(subtab);
}

void end_page()
{
    auto& s = state();
    s.page.clear();
    s.subtab.clear();
    s.sections.clear();
}

void push_section(const std::string_view section)
{
    if (!state().page.empty())
        state().sections.emplace_back(section);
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

ImGuiID record_row(const char* label, std::span<const std::string_view> popups)
{
    auto& s = state();
    // Rows that own a popup panel are ordinary visible rows and stay indexed. What is left out is content drawn inside
    // the popup itself: the finder has no way to open a panel, so those rows would only ever fail to reveal.
    auto in_popup = false;
    for (auto* window = GImGui->CurrentWindow; window != nullptr; window = window->ParentWindow)
    {
        if ((window->Flags & ImGuiWindowFlags_Popup) != 0)
        {
            in_popup = true;
            break;
        }
    }
    (void)popups;
    if (label == nullptr || label[0] == '\0' || s.page.empty() || in_popup)
        return 0;
    // A row's id is only worth hashing while something reads the index or a jump is waiting for this row.
    if (!wanted() && s.focus_id == 0)
        return 0;
    auto id = chain(ImHashStr(s.page.data(), s.page.size(), 0), s.subtab);
    for (const auto& section : s.sections)
        id = chain(id, section);
    id = chain(id, label);
    if (!wanted())
        return id;
    const auto [item, inserted] = s.by_id.try_emplace(id, s.rows.size());
    if (!inserted)
        return id;
    // BeginDisabled() dims through style.Alpha and these controls paint their own colors, so the item flag is what
    // tells a locked row apart from a normal one.
    const auto locked = (GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    s.rows.push_back(
        entry{id, s.page, s.subtab, s.sections.empty() ? std::string{} : s.sections.back(), label, locked});
    item->second = s.rows.size() - 1;
    return id;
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
    return wanted();
}

probe_scope::probe_scope()
{
    ++state().probe_depth;
}

probe_scope::~probe_scope()
{
    auto& s = state();
    if (s.probe_depth > 0)
        --s.probe_depth;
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
}

float ring_alpha(const ImGuiID id)
{
    auto& s = state();
    if (s.ring_id != id)
        return 0.0f;
    const auto elapsed = static_cast<float>(ImGui::GetTime() - s.ring_start);
    if (elapsed > ring_window())
    {
        s.ring_id = 0;
        return 0.0f;
    }
    // Three quick pulses, then a fade: enough to find the row at a glance without leaving anything behind.
    const auto pulse = 0.55f + 0.45f * std::cos(elapsed * 12.0f);
    const auto fade = elapsed < ring_window() - 0.6f ? 1.0f : (ring_window() - elapsed) / 0.6f;
    return pulse * fade;
}

std::string_view alias(const std::string_view label)
{
    for (const auto& item : k_aliases)
        if (label == item.label)
            return item.extra;
    return {};
}

std::string_view focus_section()
{
    return state().reveal_section;
}
} // namespace ui::control_index
