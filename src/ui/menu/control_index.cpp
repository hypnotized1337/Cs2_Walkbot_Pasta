#include <stdafx.hpp>
#include <ui/menu/control_index.hpp>
#include <imgui_internal.h>
#include <algorithm>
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
    {"Relaxed Walking", "calm slow pause stop look around"},
    {"Soft Spray", "calm smooth burst rest recoil"},
    {"Enable Bunny Hop", "bhop bunnyhop hop auto jump"},
    {"Jump", "space bunny bhop hop"},
    {"Configs", "profiles settings save load config cfg preset"},
    {"FOV", "fov field of view aim cone"},
    {"Accent", "accent colour color tint"},
    {"Menu Size", "scale size dpi interface ui zoom"},
    {"Chams Visible", "esp glow chams wallhack model"},
    {"Chams Occluded", "esp glow chams wallhack occluded"},
    {"Auto Scope", "scope scoped zoom sniper"},
    {"Auto Crouch", "crouch duck low"},
    {"Auto Knife", "knife melee stab"},
    {"Auto Weapon Switch", "weapon switch swap pick"},
    {"Aim Key", "aim aimbot key bind hold"},
    {"Auto Reload", "reload ammo magazine"},
    {"Preset", "legit medium rage preset behaviour style"},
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

    // Open popup chain, outermost first. A nested popup used to overwrite the owner and clear it on the way out, which
    // lost the outer popup for every row drawn after the inner one and made deep rows unreachable.
    struct popup_owner_t
    {
        std::string label;
        ImGuiID id{};
    };
    std::vector<popup_owner_t> popups;
    ImGuiID last_row_id = 0;
    std::vector<ImGuiID> pending_popups;

    ImGuiID focus_id = 0;
    ImGuiID detail_id = 0;
    // Two rings: the searched control and, when it lives inside a popup, the row that owns the popup. Both breathe on
    // one clock so they read as a pair rather than as two unrelated flashes.
    ImGuiID ring_primary = 0;
    ImGuiID ring_secondary = 0;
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

// The ring runs this long from its first drawn frame. Shared with begin_page so a ring whose row stopped drawing (its
// popup closed under it) still releases the index instead of keeping every row awake for the rest of the session.
constexpr double k_ring_life = 3.2;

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
    for (const auto& popup : s.popups)
    {
        key += popup.label;
        key += '|';
    }
    key += tag;
    key += '|';
    key += label;
    return key;
}

ImGuiID make_id(const state_t& s, const char* tag, std::string_view label)
{
    const auto key = context_key(s, tag, label);
    return ImHashStr(key.c_str(), key.size(), 0);
}

// Section ids are keyed by page and subtab only. A wide card owns a title but the page's body pushes the section its
// rows are filed under, so the card has to be able to resolve its own id before that push happens.
ImGuiID make_section_id(const state_t& s, const std::string_view section)
{
    auto key = std::string{"index|"};
    key += s.page;
    key += '|';
    key += s.subtab;
    key += "|section|";
    key += section;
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
    item.sections = s.sections;
    item.label = std::string{label};
    item.owner = s.popups.empty() ? std::string{} : s.popups.back().label;
    item.owner_id = s.popups.empty() ? ImGuiID{0} : s.popups.back().id;
    for (const auto& popup : s.popups)
    {
        item.owners.push_back(popup.label);
        item.owner_ids.push_back(popup.id);
    }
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
    // A lit ring keeps the index awake too. Rows only get an id back while something is watching, and the jump clears
    // the pending id on the frame the row takes it -- with just the pending id here, every row reported 0 from the next
    // frame on and the highlight could never be drawn past the frame it started on.
    return s.recording || s.probe_depth > 0 || s.focus_id != 0 || s.detail_id != 0 || s.ring_primary != 0 ||
           s.ring_secondary != 0;
}
} // namespace

void begin_page(const std::string_view page, const std::string_view subtab)
{
    auto& s = state();
    s.page.assign(page);
    s.subtab.assign(subtab);
    s.sections.clear();
    s.popups.clear();
    // A reveal lasts exactly the frame its row is drawn in; the page opens with it cleared so the next frame cannot
    // scroll again under the player's own scrolling.
    s.reveal_section.clear();
    // An armed id that has not drawn yet keeps ring_start at zero (the clock starts at the first row that takes it), so
    // only a ring that started and then stopped drawing is expired here.
    if ((s.ring_primary != 0 || s.ring_secondary != 0) && s.ring_start != 0.0 &&
        ImGui::GetTime() - s.ring_start > k_ring_life)
    {
        s.ring_primary = 0;
        s.ring_secondary = 0;
        s.ring_start = 0.0;
    }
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
    s.popups.clear();
}

void push_section(const std::string_view section)
{
    auto& s = state();
    if (s.page.empty())
        return;
    s.sections.emplace_back(section);
    if (wanted())
        append(s, make_section_id(s, section), section, level::section);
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
    s.popups.push_back({std::string{owner}, s.last_row_id});
    pushed_ = true;
}

popup_scope::~popup_scope()
{
    auto& s = state();
    if (!pushed_ || s.popups.empty())
        return;
    s.popups.pop_back();
}

ImGuiID record_row(const char* label, std::span<const std::string_view> popups)
{
    auto& s = state();
    // Rows that own a popup panel are ordinary visible rows and stay indexed. Content inside the popup itself is drawn
    // inside a popup window: it is indexed too, but only through popup_scope, which is what tells the finder whose
    // popup to open on the jump.
    if (s.popups.empty())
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
    auto& pending = state().pending_popups;
    if (owner_id == 0 || std::find(pending.begin(), pending.end(), owner_id) != pending.end())
        return;
    pending.push_back(owner_id);
}

bool popup_requested()
{
    auto& s = state();
    const auto it = std::find(s.pending_popups.begin(), s.pending_popups.end(), s.last_row_id);
    if (it == s.pending_popups.end())
        return false;
    s.pending_popups.erase(it);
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
    auto& s = state();
    s.focus_id = id;
    s.detail_id = 0;
    // A fresh jump replaces whatever is breathing from the previous one.
    s.ring_primary = 0;
    s.ring_secondary = 0;
    s.ring_start = 0.0;
}

void focus_detail(const ImGuiID id)
{
    state().detail_id = id;
}

bool consume_focus(const ImGuiID id)
{
    auto& s = state();
    if (id == 0)
        return false;
    bool matched = false;
    if (s.focus_id == id)
    {
        s.focus_id = 0;
        s.ring_primary = id;
        matched = true;
    }
    if (s.detail_id == id)
    {
        s.detail_id = 0;
        if (!matched)
            s.ring_secondary = id;
        matched = true;
    }
    if (!matched)
        return false;
    // The breath starts at the first row that draws, not at the jump: both rings then share one clock even when the
    // popup's content is submitted a frame later than its owner.
    s.ring_start = 0.0;
    const auto it = s.by_id.find(id);
    s.reveal_section = it == s.by_id.end() ? std::string{} : s.rows[it->second].section;
    return true;
}

bool pending_focus()
{
    const auto& s = state();
    return s.focus_id != 0 || s.detail_id != 0;
}

void clear_focus()
{
    state().focus_id = 0;
    state().detail_id = 0;
    state().pending_popups.clear();
}

void clear_reveal()
{
    auto& s = state();
    clear_focus();
    s.ring_primary = 0;
    s.ring_secondary = 0;
    s.ring_start = 0.0;
}

float reveal_ring(const ImGuiID id)
{
    auto& s = state();
    if (id == 0)
        return 0.0f;
    if (s.focus_id == id || s.detail_id == id)
        static_cast<void>(consume_focus(id));
    return ring_alpha(id);
}

float reveal_dynamic(const char* label)
{
    auto& s = state();
    if (label == nullptr || label[0] == '\0' || s.page.empty())
        return 0.0f;
    // This runs for every action button on the configs page on every frame. With no focus and no ring there is nothing
    // this id could match, so the hash key is only built once something is actually armed.
    if (s.focus_id == 0 && s.detail_id == 0 && s.ring_primary == 0 && s.ring_secondary == 0)
        return 0.0f;
    return reveal_ring(make_id(s, "dyn", label));
}

float ring_alpha(const ImGuiID id)
{
    auto& s = state();
    if (id == 0 || (id != s.ring_primary && id != s.ring_secondary))
        return 0.0f;
    if (s.ring_start == 0.0)
        s.ring_start = ImGui::GetTime();
    const auto elapsed = static_cast<float>(ImGui::GetTime() - s.ring_start);
    // The control the finder picked breathes in the accent for a few seconds after its page appears: a smooth rise, a
    // short hold at full strength, a smooth fall, then fully dark before the next breath. Slower and softer at the edges
    // than the strobe this replaced, but still on and off -- the row has to read as "this one" on a page the player has
    // never seen, and a single fade was easy to miss. After the run nothing is drawn and the ring releases the index.
    constexpr float k_rise = 0.18f;
    constexpr float k_hold = 0.12f;
    constexpr float k_fall = 0.18f;
    constexpr float k_period = 0.72f; // rise, hold, fall, then 0.24 s dark
    constexpr float k_life = static_cast<float>(k_ring_life);
    if (elapsed > k_life)
    {
        s.ring_primary = 0;
        s.ring_secondary = 0;
        s.ring_start = 0.0;
        return 0.0f;
    }
    const auto phase = std::fmod(elapsed, k_period);
    if (phase >= k_rise + k_hold + k_fall)
        return 0.0f;
    const auto smooth = [](const float t) { return t * t * (3.0f - 2.0f * t); };
    if (phase < k_rise)
        return smooth(phase / k_rise);
    if (phase < k_rise + k_hold)
        return 1.0f;
    return smooth((k_rise + k_hold + k_fall - phase) / k_fall);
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
    return make_section_id(s, section);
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
