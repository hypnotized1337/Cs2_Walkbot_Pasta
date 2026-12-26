#include <stdafx.hpp>
#include <features/misc/walk_bot_detail.hpp>
#include <config/misc.hpp>
#include <game/state/services.hpp>
#include <simulation/collision.hpp>

#include <algorithm>
#include <cmath>

// Avoid Fire: the ways planned lead round burning floor, the bot waits at the edge of a fire it cannot walk round, and
// steps out of one that starts under its feet. Movement worker only.
namespace features::misc
{
using namespace walk_detail;

namespace
{
constexpr float k_fire_ahead = 500.0f; // how far along the way it looks for fire
constexpr float k_fire_stop = 48.0f;   // it stops this far before the fire: the feet slide on a little
} // namespace

void walk_bot_t::see_fire(const bool wanted, const player_state& player)
{
    m_flames.clear();
    if (!wanted)
        return;
    const auto projectiles = game::world().projectiles();
    if (!projectiles)
        return;
    for (const auto& projectile : *projectiles)
        if (projectile.subtype == game::projectile_kind::molotov_fire &&
            projectile.origin.distance(player.origin) < 3000.0f)
            m_flames.insert(m_flames.end(), projectile.fire_points.begin(), projectile.fire_points.end());
}

std::vector<bool> walk_bot_t::burning_areas(const simulation::nav_graph& graph) const
{
    std::vector<bool> burning;
    if (m_flames.empty())
        return burning;
    burning.resize(graph.areas().size());
    for (std::size_t i = 0; i < burning.size(); ++i)
    {
        const auto& area = graph.areas()[i];
        burning[i] = std::ranges::any_of(
            m_flames,
            [&](const auto& flame)
            {
                const auto x = std::max({area.mins.x - flame.x, 0.0f, flame.x - area.maxs.x});
                const auto y = std::max({area.mins.y - flame.y, 0.0f, flame.y - area.maxs.y});
                return std::hypot(x, y) < walk_logic::k_fire_clear && flame.z > area.mins.z - 64.0f &&
                       flame.z < area.maxs.z + 72.0f;
            });
    }
    return burning;
}

std::optional<float> walk_bot_t::fire_ahead(const path& route) const
{
    const auto progress = m_progress.load(std::memory_order_acquire);
    float crossing_from = 0.0f;
    float crossing_to = -1.0f;
    for (const auto& point : route)
    {
        if (point.act != action::none)
        {
            crossing_from = point.distance;
            crossing_to = point.goal_distance;
        }
        if (point.distance < progress)
            continue;
        if (point.distance > progress + k_fire_ahead)
            break;
        if (walk_logic::fire_distance(point.position, m_flames) >= walk_logic::k_fire_clear)
            continue;
        // Fire under a jump or at its landing has to stop the bot before the take-off.
        const auto from = point.distance <= crossing_to ? crossing_from : point.distance;
        return std::max(from - progress, 0.0f);
    }
    return std::nullopt;
}

// Whether to stand still for a fire on the way. Looks for a way round it first, about once a second.
bool walk_bot_t::wait_for_fire(const simulation::nav_graph& graph, std::shared_ptr<const path>& route,
                               const player_state& player, const bool recorded, const clock::time_point now)
{
    if (m_flames.empty())
    {
        m_fire_replan = false;
        return false;
    }
    auto ahead = fire_ahead(*route);
    // A recorded route is walked as it was recorded: there the bot only waits.
    if ((ahead || m_fire_replan) && !recorded && now >= m_next_fire_plan)
    {
        m_next_fire_plan = now + std::chrono::seconds(1);
        m_fire_replan = false;
        const auto goal = m_destination; // written by this thread only
        if (const auto area = graph.locate(goal, 160.0f);
            area >= 0 && plan_to(graph, player, static_cast<std::uint32_t>(area), goal, false, true))
        {
            {
                std::scoped_lock lock(m_route_mutex);
                route = m_path;
            }
            ahead = fire_ahead(*route);
        }
    }
    // Already standing in it with no way out found: walking on is better than waiting there.
    return ahead && *ahead <= k_fire_stop &&
           walk_logic::fire_distance(player.origin, m_flames) >= walk_logic::k_fire_reach;
}

bool walk_bot_t::leaving_fire() const noexcept
{
    return recent(m_leaving_fire_at.load(std::memory_order_acquire), clock::now(), std::chrono::milliseconds(100));
}

// Presses the keys towards the nearest floor that does not burn. False when there is no need or no way.
bool walk_bot_t::leave_fire(const player_state& player, const clock::time_point now)
{
    const bool leaving = m_fire_way.length() > 0.5f;
    const auto& world = simulation::collision();
    if (m_flames.empty() || !player.on_ground || player.on_ladder || !world.valid() ||
        walk_logic::fire_distance(player.origin, m_flames) >=
            (leaving ? walk_logic::k_fire_clear : walk_logic::k_fire_reach))
    {
        m_fire_way = {};
        return false;
    }
    if (now >= m_next_fire_way)
    {
        m_next_fire_way = now + std::chrono::milliseconds(100);
        constexpr foundation::vec3 k_knee{0.0f, 0.0f, 26.0f};
        // Floor all the way, a small step up or down at most: out of the fire must not mean off a ledge.
        const auto walkable = [&](const foundation::vec3& end)
        {
            const auto way = flat_direction(end - player.origin);
            if (world.trace_ray(player.origin + k_knee, end + k_knee + way * 16.0f).hit)
                return false;
            const auto length = distance_2d(player.origin, end);
            for (float along = 32.0f; along < length + 16.0f; along += 32.0f)
            {
                const auto at = player.origin + way * std::min(along, length) + k_knee;
                if (!world.trace_ray(at, at - foundation::vec3{0.0f, 0.0f, 50.0f}).hit)
                    return false;
            }
            return true;
        };
        m_fire_way = walk_logic::way_out_of_fire(player.origin, m_fire_way, m_flames, walkable);
    }
    if (m_fire_way.length() < 0.5f)
        return false;
    m_fire_replan = true;
    m_leaving_fire_at.store(now.time_since_epoch().count(), std::memory_order_release);
    (void)set_control(m_jump, false);
    (void)set_control(m_duck, false);
    press_towards(m_fire_way, player.view.y);
    return true;
}
} // namespace features::misc
