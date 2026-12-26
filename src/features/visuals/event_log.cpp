#include <stdafx.hpp>
#include <features/visuals/event_log.hpp>
#include <config/settings.hpp>
#include <game/state/constants.hpp>
#include <render/text/localization.hpp>

namespace features::visuals
{
namespace
{
[[nodiscard]] const char* body_part(const int hitgroup)
{
    namespace group = game::rules::hitgroup;
    switch (hitgroup)
    {
        case group::head:
            return "head";
        case group::neck:
            return "neck";
        case group::chest:
            return "chest";
        case group::stomach:
            return "stomach";
        case group::left_arm:
            return "left arm";
        case group::right_arm:
            return "right arm";
        case group::left_leg:
            return "left leg";
        case group::right_leg:
            return "right leg";
        default:
            return nullptr;
    }
}
} // namespace

std::string describe_hit(const hit_report& hit)
{
    using render::localization::tr;
    const auto marked = [](std::string_view text)
    {
        std::string result{k_event_mark};
        // Player names are free text: a control character in one must not switch the highlighting.
        std::ranges::copy_if(text, std::back_inserter(result), [](const char c)
                             { return static_cast<unsigned char>(c) >= 0x20; });
        result += k_event_mark;
        return result;
    };
    const auto name = marked(hit.name.empty() ? tr("an enemy") : hit.name.c_str());
    const auto damage = marked(std::to_string(hit.damage));
    const auto left = marked(std::to_string(std::max(0, hit.health_left)));
    if (hit.utility != nullptr)
    {
        const auto utility = marked(tr(hit.utility));
        return std::vformat(tr("Hurt {0} with {1} for {2} damage ({3} health left)"),
                            std::make_format_args(name, utility, damage, left));
    }
    if (const auto* part = body_part(hit.hitgroup))
    {
        const auto place = marked(tr(part));
        return std::vformat(tr("Hit {0} in the {1} for {2} damage ({3} health left)"),
                            std::make_format_args(name, place, damage, left));
    }
    return std::vformat(tr("Hit {0} for {1} damage ({2} health left)"), std::make_format_args(name, damage, left));
}

void event_log_t::push(std::string text, const event_kind kind, const event_category category)
{
    const auto runtime_settings = config::get_runtime_snapshot();
    if (!runtime_settings->general.m_event_log.enabled)
        return;
    if (text.empty())
        return;
    std::scoped_lock lock(m_mutex);
    m_entries.push_back({++m_sequence, std::move(text), kind, category, std::chrono::steady_clock::now()});
    while (m_entries.size() > 64)
        m_entries.pop_front();
}

void event_log_t::push_throttled(const std::uint32_t key, const std::string_view text, const event_kind kind,
                                 const std::chrono::milliseconds interval, const event_category category)
{
    const auto runtime_settings = config::get_runtime_snapshot();
    if (!runtime_settings->general.m_event_log.enabled)
        return;
    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(m_mutex);
    for (auto& [stored_key, timestamp] : m_throttles)
    {
        if (stored_key != key)
            continue;
        if (now - timestamp < interval)
            return;
        timestamp = now;
        m_entries.push_back({++m_sequence, std::string(text), kind, category, now});
        while (m_entries.size() > 64)
            m_entries.pop_front();
        return;
    }
    m_throttles.emplace_back(key, now);
    m_entries.push_back({++m_sequence, std::string(text), kind, category, now});
    while (m_entries.size() > 64)
        m_entries.pop_front();
}

std::uint64_t event_log_t::begin_trigger_shot(std::string source, const bool seed)
{
    const auto runtime_settings = config::get_runtime_snapshot();
    if (!runtime_settings->general.m_event_log.enabled || source.empty())
        return 0;
    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(m_mutex);
    const auto sequence = ++m_sequence;
    m_entries.push_back({sequence, std::format("{}: shot pending", source), event_kind::info, event_category::shot, now,
                         now + std::chrono::milliseconds(1200), std::move(source), true, false, seed});
    while (m_entries.size() > 64)
        m_entries.pop_front();
    return sequence;
}

void event_log_t::mark_latest_trigger_consumed()
{
    const auto runtime_settings = config::get_runtime_snapshot();
    if (!runtime_settings->general.m_event_log.enabled)
        return;
    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(m_mutex);
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        if (!it->pending || it->category != event_category::shot)
            continue;
        if (now > it->deadline)
            break;
        it->command_consumed = true;
        it->text = std::format("{}: shot registered", it->source);
        return;
    }
}

bool event_log_t::resolve_latest_trigger_shot(const std::string& text, const bool killed)
{
    const auto runtime_settings = config::get_runtime_snapshot();
    if (!runtime_settings->general.m_event_log.enabled || text.empty())
        return false;
    const auto now = std::chrono::steady_clock::now();
    std::scoped_lock lock(m_mutex);
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        if (!it->pending || it->category != event_category::shot)
            continue;
        if (now > it->deadline)
            break;
        it->pending = false;
        it->command_consumed = true;
        it->kind = killed ? event_kind::kill : event_kind::hit;
        it->category = killed ? event_category::kill : event_category::hit;
        it->timestamp = now;
        it->text = text;
        return true;
    }
    return false;
}

std::vector<event_log_entry> event_log_t::snapshot(const float lifetime_seconds, const int maximum)
{
    const auto runtime_settings = config::get_runtime_snapshot();
    const auto now = std::chrono::steady_clock::now();
    const auto lifetime = std::chrono::duration<float>(std::clamp(lifetime_seconds, 0.5f, 20.0f));
    const auto limit = std::clamp(maximum, 1, 12);
    const auto& cfg = runtime_settings->general.m_event_log;
    const auto visible = [&](const event_category category)
    {
        switch (category)
        {
            case event_category::shot:
                return cfg.show_shots;
            case event_category::hit:
                return cfg.show_hits;
            case event_category::kill:
                return cfg.show_kills;
            case event_category::miss:
                return cfg.show_misses;
            case event_category::blocked:
                return cfg.show_blocked;
            default:
                return cfg.show_info;
        }
    };
    std::vector<event_log_entry> result{};
    result.reserve(static_cast<std::size_t>(limit));
    std::scoped_lock lock(m_mutex);
    for (auto& entry : m_entries)
    {
        if (!entry.pending || now < entry.deadline)
            continue;
        entry.pending = false;
        entry.kind = event_kind::blocked;
        entry.category = event_category::miss;
        entry.timestamp = now;
        if (!entry.command_consumed)
            entry.text = std::format("{}: shot rejected - input not consumed", entry.source);
        else if (entry.seed)
            entry.text = std::format("{}: miss - no server damage (possible tick/seed mismatch)", entry.source);
        else
            entry.text = std::format("{}: miss - no server-confirmed damage", entry.source);
    }
    for (auto it = m_entries.rbegin(); it != m_entries.rend() && static_cast<int>(result.size()) < limit; ++it)
    {
        if (now - it->timestamp <= lifetime && visible(it->category))
            result.push_back(*it);
    }
    std::ranges::reverse(result);
    return result;
}

} // namespace features::visuals
