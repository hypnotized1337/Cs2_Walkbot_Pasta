#pragma once

// Decisions of the walk bot that do not touch the game: which enemy to chase, which random point to walk to, whether
// a reload can be finished unseen, how a key sequence is spelled, and how a recorded route is stored. Kept free of game
// and Windows state so the tests can drive them directly.

#include <foundation/math/vector.hpp>
#include <game/state/constants.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace features::misc::walk_logic
{
// ---------------------------------------------------------------------------------------------------------------------
// Headway: whether the feet actually get anywhere. Speed alone misses counter-strafing on one spot, where the velocity
// flips back and forth and stays high while the player goes nowhere.

class headway
{
public:
    using clock = std::chrono::steady_clock;
    // How long the feet have stayed within `radius` (on the ground plane) of one spot while keys were pressed.
    clock::duration update(const foundation::vec3& feet, const clock::time_point now, const bool pressing,
                           const float radius = 96.0f)
    {
        const auto dx = feet.x - m_anchor.x;
        const auto dy = feet.y - m_anchor.y;
        if (!m_valid || !pressing || dx * dx + dy * dy > radius * radius)
        {
            m_anchor = feet;
            m_since = now;
            m_valid = true;
        }
        return now - m_since;
    }
    void reset() noexcept { m_valid = false; }

private:
    foundation::vec3 m_anchor{};
    clock::time_point m_since{};
    bool m_valid{};
};

// ---------------------------------------------------------------------------------------------------------------------
// Fight hand: the two things it can know ahead instead of chasing with its smoothing.

// Undoes the recoil as it comes. The smoothing is there for turning onto a target; left to follow the kick as well, a
// calm hand trails the climb of a spray and its bullets land above the target.
class recoil_follow
{
public:
    struct result
    {
        foundation::vec2 step{};    // degrees to move the view now
        foundation::vec2 pending{}; // the part of the aim error this owns, not to be smoothed a second time
    };

    // `punch` is the bullet-scale punch the game adds to the view (pitch, yaw).
    result update(const foundation::vec2& punch, const float dt, const float response = k_response)
    {
        if (!m_valid)
        {
            m_last = punch; // what is already there belongs to the ordinary error
            m_left = {};
            m_valid = true;
        }
        m_left.x -= punch.x - m_last.x;
        m_left.y -= punch.y - m_last.y;
        m_last = punch;
        const auto pending = m_left;
        const auto share = 1.0f - std::exp(-std::max(dt, 0.0f) / std::max(response, k_response));
        const foundation::vec2 step{m_left.x * share, m_left.y * share};
        m_left.x -= step.x;
        m_left.y -= step.y;
        return {step, pending};
    }
    void reset() noexcept { m_valid = false; }

private:
    static constexpr float k_response = 0.015f; // seconds; about one server tick
    foundation::vec2 m_last{};
    foundation::vec2 m_left{};
    bool m_valid{};
};

// The hand of Relaxed Walking: a critically damped spring. Its speed never jumps, it slows down before it arrives and does not swing
// past, also when the point it goes to changes halfway.
class smooth_hand
{
public:
    // Degrees to move now. `response` is about how far, in seconds, the hand trails a moving point; `max_speed` is in
    // degrees per second.
    foundation::vec2 update(const foundation::vec2& error, const float response, const float max_speed, const float dt)
    {
        const auto omega = 2.0f / std::max(response, 0.02f);
        const auto damping = 1.0f + 2.0f * omega * dt + omega * omega * dt * dt; // implicit step: stable at any dt
        m_speed = {(m_speed.x + omega * omega * dt * error.x) / damping,
                   (m_speed.y + omega * omega * dt * error.y) / damping};
        if (const auto speed = std::hypot(m_speed.x, m_speed.y); speed > max_speed)
            m_speed = {m_speed.x * max_speed / speed, m_speed.y * max_speed / speed};
        return {m_speed.x * dt, m_speed.y * dt};
    }
    // The other hands report their speed, so a change between them has no jolt either.
    void moving_at(const foundation::vec2& speed) noexcept { m_speed = speed; }
    void reset() noexcept { m_speed = {}; }

private:
    foundation::vec2 m_speed{};
};

// A setting of 0..100 percent as 0..1, and nothing while its feature is off.
[[nodiscard]] constexpr float strength(const bool on, const int percent) noexcept
{
    return on ? static_cast<float>(std::clamp(percent, 0, 100)) * 0.01f : 0.0f;
}

// How long the fight hand takes, in seconds, to close most of a small gap while it follows an enemy. `smoothing` is 0..1.
[[nodiscard]] inline float follow_time(const float smoothing, const float speed) noexcept
{
    return (0.04f + 0.22f * std::clamp(smoothing, 0.0f, 1.0f)) / std::sqrt(std::clamp(speed, 0.4f, 2.5f));
}

// The hitboxes own aim may aim at and shoot on one enemy. Avoid One Taps takes the head away until the enemy is down to
// half its health. With nothing but the head selected it stays: a bot that may not shoot at all just stands there.
[[nodiscard]] constexpr int own_aim_parts(const int selected, const int head, const bool avoid_one_tap,
                                          const int health) noexcept
{
    const auto rest = selected & ~head;
    return avoid_one_tap && health > 50 && rest != 0 ? rest : selected;
}

// What the autofire may hit when the aimed part has yielded no shot for a while: anything allowed, except that Prefer
// Body Aim does not turn a shot at the body into one at the head.
[[nodiscard]] constexpr int fallback_parts(const int aimed, const int allowed, const int head,
                                           const bool prefer_body) noexcept
{
    return aimed | (prefer_body ? allowed & ~head : allowed);
}

// Which body hitbox is aimed at first, lower first: the middle of the chest, then away from the head. Taking the one
// nearest the crosshair instead meant the top of the chest, because the view rests at head height: with the head
// switched off, half the bullets still went into it.
[[nodiscard]] constexpr int body_rank(const int hitbox) noexcept
{
    switch (hitbox)
    {
        case 5:
            return 0;
        case 4:
            return 1;
        case 3:
            return 2;
        case 6:
            return 3;
        default:
            return 4;
    }
}

// Whether a movement key is down for a wish that has `along` of its axis. A key already down is kept a little longer when
// relaxed, so a wish close to the limit does not tap it.
[[nodiscard]] constexpr bool holds_axis(const float along, const bool down, const float relaxed) noexcept
{
    return along > (down ? 0.38f - 0.14f * relaxed : 0.38f);
}

// Where an enemy will be a few hundredths of a second from now, by the game's own movement rules: straight on with the
// acceleration it is showing, never past the point where it would stop, and a falling arc in the air.
class target_motion
{
public:
    // Once per world sample. `sim_time` is the game time the sample belongs to.
    void observe(const std::uintptr_t id, const foundation::vec3& origin, const foundation::vec3& velocity,
                 const bool on_ground, const float sim_time)
    {
        const auto finite = [](const foundation::vec3& v)
        { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
        if (!finite(origin) || !finite(velocity) || velocity.length() > 2000.0f)
        {
            m_id = 0;
            return;
        }
        const auto dt = sim_time - m_time;
        if (id != m_id || !(dt >= 0.0f) || dt > 0.25f || origin.distance(m_origin) > 150.0f)
        {
            m_acceleration = {}; // another enemy, a respawn or a teleport: no history
            m_samples = 1;
        }
        else if (dt > 0.0f)
        {
            foundation::vec3 seen{(velocity.x - m_velocity.x) / dt, (velocity.y - m_velocity.y) / dt, 0.0f};
            const bool turned = velocity.x * m_velocity.x + velocity.y * m_velocity.y < 0.0f;
            if (turned || std::hypot(seen.x, seen.y) > k_max_acceleration)
            {
                m_acceleration = {};
                m_samples = 1;
            }
            else
            {
                const auto blend = 1.0f - std::exp(-dt / 0.03f);
                m_acceleration.x += (seen.x - m_acceleration.x) * blend;
                m_acceleration.y += (seen.y - m_acceleration.y) * blend;
                ++m_samples;
            }
        }
        m_id = id;
        m_origin = origin;
        m_velocity = velocity;
        m_on_ground = on_ground;
        m_time = sim_time;
    }

    [[nodiscard]] bool tracks(const std::uintptr_t id) const noexcept { return id != 0 && id == m_id; }

    // How far it moves in `seconds`.
    [[nodiscard]] foundation::vec3 displacement(const float seconds, const float gravity = 800.0f) const
    {
        if (m_id == 0 || !(seconds > 0.0f))
            return {};
        auto t = std::min(seconds, 0.12f);
        if (!m_on_ground)
            return {m_velocity.x * t, m_velocity.y * t, m_velocity.z * t - 0.5f * gravity * t * t};
        const auto a = m_samples >= 3 ? m_acceleration : foundation::vec3{};
        // Braking ends at a standstill; carrying it on would send the aim backwards.
        const auto along = a.x * m_velocity.x + a.y * m_velocity.y;
        if (along < 0.0f)
            t = std::min(t, (m_velocity.x * m_velocity.x + m_velocity.y * m_velocity.y) / -along);
        return {m_velocity.x * t + 0.5f * a.x * t * t, m_velocity.y * t + 0.5f * a.y * t * t, 0.0f};
    }

    [[nodiscard]] foundation::vec3 velocity() const noexcept
    {
        return m_id == 0 ? foundation::vec3{}
                         : foundation::vec3{m_velocity.x, m_velocity.y, m_on_ground ? 0.0f : m_velocity.z};
    }
    void reset() noexcept { m_id = 0; }

private:
    static constexpr float k_max_acceleration = 4500.0f; // more is a correction by the server, not running
    std::uintptr_t m_id{};
    foundation::vec3 m_origin{};
    foundation::vec3 m_velocity{};
    foundation::vec3 m_acceleration{};
    float m_time{};
    int m_samples{};
    bool m_on_ground{true};
};

// How good a prediction with a fixed lead is: every guess is kept until its moment comes and is then compared with where
// the enemy really went, next to simply aiming at where it was seen. Both are running averages in units.
class prediction_meter
{
public:
    void sample(const std::uintptr_t id, const float time, const foundation::vec3& origin, const foundation::vec3& offset,
                const float lead)
    {
        if (id != m_id || time < m_time || time - m_time > 0.25f || std::abs(lead - m_lead) > 1e-4f)
        {
            *this = {};
            m_id = id;
            m_lead = lead;
        }
        else if (time > m_time)
        {
            while (!m_open.empty() && m_open.front().due <= time)
            {
                const auto guess = m_open.front();
                m_open.pop_front();
                const auto actual =
                    m_origin + (origin - m_origin) * std::clamp((guess.due - m_time) / (time - m_time), 0.0f, 1.0f);
                const auto plain = std::hypot(actual.x - guess.from.x, actual.y - guess.from.y);
                const auto led = std::hypot(actual.x - guess.to.x, actual.y - guess.to.y);
                if (plain < 2.0f && led < 2.0f)
                    continue; // standing still says nothing about either
                const auto share = m_count < 40 ? 1.0f / static_cast<float>(m_count + 1) : 0.025f;
                m_led += (led - m_led) * share;
                m_plain += (plain - m_plain) * share;
                ++m_count;
            }
        }
        else
            return; // the same world sample again
        m_time = time;
        m_origin = origin;
        m_open.push_back({time + lead, origin, origin + offset});
    }
    [[nodiscard]] bool ready() const noexcept { return m_count >= 10; }
    [[nodiscard]] float with_prediction() const noexcept { return m_led; }
    [[nodiscard]] float without() const noexcept { return m_plain; }

private:
    struct guess
    {
        float due{};
        foundation::vec3 from{};
        foundation::vec3 to{};
    };
    std::deque<guess> m_open{};
    std::uintptr_t m_id{};
    foundation::vec3 m_origin{};
    float m_time{};
    float m_lead{};
    float m_led{};
    float m_plain{};
    int m_count{};
};

// How fast (degrees a second: pitch, yaw) a point at `to` from the eye moves across the view at `velocity`.
[[nodiscard]] inline foundation::vec2 angular_rate(const foundation::vec3& to, const foundation::vec3& velocity)
{
    constexpr float k_degrees = 57.2957795f;
    constexpr float k_limit = 400.0f; // nobody tracks faster; right next to someone the angle explodes
    const auto flat_sqr = to.x * to.x + to.y * to.y;
    if (!(flat_sqr > 32.0f * 32.0f))
        return {};
    const auto flat = std::sqrt(flat_sqr);
    const auto closing = (to.x * velocity.x + to.y * velocity.y) / flat;
    const auto yaw = (to.x * velocity.y - to.y * velocity.x) / flat_sqr * k_degrees;
    const auto pitch = -(velocity.z * flat - to.z * closing) / (flat_sqr + to.z * to.z) * k_degrees;
    return {std::clamp(pitch, -k_limit, k_limit), std::clamp(yaw, -k_limit, k_limit)};
}

// ---------------------------------------------------------------------------------------------------------------------
// Hunt: which enemy to run at.

struct hunt_candidate
{
    std::uintptr_t id{};
    float distance{}; // how far away (route length when known, else straight)
};

// Keeps the current target unless another one is clearly closer: closer than `switch_ratio` of the current target's
// distance. Two enemies on opposite sides at similar distances therefore never make the bot swing back and forth.
[[nodiscard]] inline std::uintptr_t choose_hunt_target(std::span<const hunt_candidate> candidates,
                                                       const std::uintptr_t current,
                                                       const float switch_ratio = 0.5f) noexcept
{
    const hunt_candidate* best = nullptr;
    const hunt_candidate* kept = nullptr;
    for (const auto& candidate : candidates)
    {
        if (!candidate.id || !std::isfinite(candidate.distance))
            continue;
        if (!best || candidate.distance < best->distance)
            best = &candidate;
        if (candidate.id == current)
            kept = &candidate;
    }
    if (!best)
        return 0;
    if (kept && kept != best && !(best->distance < kept->distance * switch_ratio))
        return kept->id;
    return best->id;
}

// ---------------------------------------------------------------------------------------------------------------------
// One firearm the player carries, as the ammo record last read it (gun_record.hpp).
struct carried_gun
{
    std::uintptr_t id{};
    bool main{};
    int clip{};
    int max_clip{};  // 0 when unknown
    int reserve{-1}; // rounds outside the magazine, -1 when unknown
    bool reloading{};
    std::uint32_t type{};
};

// Enough in the magazine to start a fight with: a fifth of it, or anything at all when its size is unknown.
[[nodiscard]] inline bool well_loaded(const carried_gun& gun) noexcept
{
    return gun.clip > 0 && gun.clip * 5 >= gun.max_clip;
}

// Could be shot, now or after a reload.
[[nodiscard]] inline bool has_rounds(const carried_gun& gun) noexcept
{
    return gun.clip > 0 || gun.reserve != 0;
}

// Which gun to take in hand: the main weapon when it is well loaded, else the pistol; with both empty the main weapon.
// Only the magazine counts, since holstering cancels a reload. `returns` says that something goes back to the main
// weapon later (Auto Weapon Switch); without that the pistol would stay for the rest of the life, so a main weapon that
// can still be reloaded is taken at once.
// `bonus` is the gun Auto Bonus Weapon picked up: it is the one to use for as long as its magazine lasts.
[[nodiscard]] inline const carried_gun* choose_gun(std::span<const carried_gun> guns, const bool returns,
                                                   const std::uintptr_t bonus = 0) noexcept
{
    if (const auto held = std::ranges::find(guns, bonus, &carried_gun::id);
        bonus != 0 && held != guns.end() && well_loaded(*held))
        return &*held;
    const carried_gun* main = nullptr;
    const carried_gun* pistol = nullptr;
    for (const auto& gun : guns)
    {
        auto& best = gun.main ? main : pistol;
        if (!best || gun.clip > best->clip)
            best = &gun;
    }
    if (!main || !pistol)
        return main ? main : pistol;
    if (well_loaded(*main) || (!returns && has_rounds(*main)))
        return main;
    if (well_loaded(*pistol))
        return pistol;
    return main->clip > 0 || pistol->clip <= 0 ? main : pistol;
}

// Auto Weapon Switch: back from the pistol to the main weapon. Asked anew every tick from the live record, so a failed
// try or a weapon change by another feature never makes it forget. An empty main weapon is fine: nobody is around, and
// it only reloads in the hand. A bonus weapon that still has rounds is no stand-in for the main weapon: it stays.
[[nodiscard]] inline bool back_to_main(std::span<const carried_gun> guns, const std::uintptr_t in_hand,
                                       const std::chrono::milliseconds since_enemy,
                                       const std::chrono::milliseconds since_switch,
                                       const std::chrono::milliseconds delay, const bool bonus_in_hand = false) noexcept
{
    if (delay.count() <= 0 || since_enemy < std::chrono::milliseconds(150) || since_switch < delay)
        return false;
    const auto held = std::ranges::find(guns, in_hand, &carried_gun::id);
    return held != guns.end() && !held->main && !(bonus_in_hand && has_rounds(*held)) &&
           std::ranges::any_of(guns, [](const auto& gun) { return gun.main && has_rounds(gun); });
}

// Whether the gun that came into the hand after a pickup tap is the bonus weapon. A gun that was not carried before is.
// One that was carried already is the bonus weapon taken out again, which follows the key at once; later than that the
// player changed guns.
[[nodiscard]] inline bool bonus_pickup(const bool carried_before, const std::chrono::milliseconds since_key) noexcept
{
    return !carried_before || since_key <= std::chrono::milliseconds(250);
}

// Blinded by a flash. The game reports the white overlay as 0..255 (or 0..1); it goes blind late and sees again only
// once the picture is mostly back, so the bot does not flip between the two while the white fades.
[[nodiscard]] inline bool flash_blind(const float overlay, const bool was_blind) noexcept
{
    if (!std::isfinite(overlay))
        return false;
    const auto white = std::clamp(overlay > 1.5f ? overlay / 255.0f : overlay, 0.0f, 1.0f);
    return white >= (was_blind ? 0.45f : 0.80f);
}

// ---------------------------------------------------------------------------------------------------------------------
// Random points: where to walk next.

struct destination_rules
{
    float min_distance{900.0f};  // straight-line distance to a candidate
    float max_distance{2600.0f}; // beyond this a walk turns into a lap across the map
    float recent_radius{700.0f}; // around a recently reached point
    float behind_penalty{1.0f};  // weight against turning back (0..1 of the score range)
};

// Score of a candidate point; empty when the point is not acceptable at all. Higher is better. `heading` is the
// player's recent walking direction (zero when unknown); `noise` is a random value in [0,1) that keeps choices varied.
[[nodiscard]] inline std::optional<float> destination_score(const foundation::vec3& player,
                                                            const foundation::vec3& heading,
                                                            const foundation::vec3& candidate,
                                                            std::span<const foundation::vec3> recent, const float noise,
                                                            const destination_rules& rules = {}) noexcept
{
    const auto dx = candidate.x - player.x;
    const auto dy = candidate.y - player.y;
    const auto distance = std::hypot(dx, dy);
    if (!std::isfinite(distance) || distance < rules.min_distance || distance > rules.max_distance)
        return std::nullopt;
    for (const auto& point : recent)
        if (std::hypot(candidate.x - point.x, candidate.y - point.y) < rules.recent_radius)
            return std::nullopt;
    float score = noise;
    const auto heading_length = std::hypot(heading.x, heading.y);
    if (heading_length > 0.1f)
    {
        // 1 straight ahead, 0 sideways, -1 straight back: turning back costs the most.
        const auto ahead = (dx * heading.x + dy * heading.y) / (distance * heading_length);
        score += rules.behind_penalty * 0.5f * (ahead - 1.0f);
    }
    return score;
}

// A route this much longer than the straight line is a detour around half the map: rejected in favour of another
// point.
[[nodiscard]] inline bool route_is_direct(const float route_length, const float straight_distance) noexcept
{
    if (!std::isfinite(route_length) || route_length <= 0.0f)
        return false;
    return route_length <= std::max(straight_distance * 2.2f, straight_distance + 900.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// Auto reload: can the reload finish before anyone can shoot?

struct threat
{
    foundation::vec3 eye{};
    foundation::vec3 velocity{};
};

// Samples the reload time: the player follows `own_eye_at(t)` (the route), each enemy keeps its velocity. Unsafe as
// soon as any enemy could see the player at any sample. `visible(a, b)` is a line-of-sight test.
[[nodiscard]] inline bool
reload_window_safe(const std::function<foundation::vec3(float)>& own_eye_at, std::span<const threat> threats,
                   const float reload_seconds,
                   const std::function<bool(const foundation::vec3&, const foundation::vec3&)>& visible,
                   const float step = 0.2f)
{
    if (!(reload_seconds > 0.0f) || !(step > 0.0f))
        return true;
    for (float t = 0.0f; t <= reload_seconds + 1e-4f; t += step)
    {
        const auto own = own_eye_at(t);
        for (const auto& enemy : threats)
        {
            const auto position = enemy.eye + enemy.velocity * t;
            if (visible(own, position))
                return false;
        }
    }
    return true;
}

// Whether the magazine is low enough to want a reload: under half, with rounds left to put in (-1 when unknown).
[[nodiscard]] inline bool wants_reload(const int clip, const int max_clip, const int reserve = -1) noexcept
{
    return max_clip > 1 && clip >= 0 && clip * 2 < max_clip && reserve != 0;
}

// How long the hands are busy, by weapon class and on the long side: a machine gun is defenceless twice as long as a
// rifle, and a check for less than the real time calls an unsafe reload safe.
[[nodiscard]] constexpr float reload_seconds(const std::uint32_t type) noexcept
{
    switch (type)
    {
        case game::rules::lmg:
            return 5.8f;
        case game::rules::precision:
            return 3.7f;
        case game::rules::shotgun:
            return 3.5f; // one shell at a time, but it can shoot in between
        case game::rules::sidearm:
            return 2.4f;
        default:
            return 3.0f;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Which enemy in sight is fought.

enum class target_choice : int
{
    crosshair = 0, // the smallest turn
    health,        // the one with the least health left
    looking,       // the one whose view points at the player, most of all when it just fired
    distance,
    count
};

struct fight_candidate
{
    float angle{};       // degrees from the crosshair
    float distance{};
    int health{};
    float their_angle{}; // degrees from its crosshair to the player
    bool just_fired{};
    bool current{};      // the one being fought
};

// Lower is better. The one being fought gets a lead, or two similar enemies would pull the aim back and forth; every
// rule but the first falls back on the smallest turn between equals.
[[nodiscard]] inline float fight_score(const target_choice choice, const fight_candidate& enemy) noexcept
{
    const auto turn = enemy.angle + enemy.distance * 0.01f;
    switch (choice)
    {
        case target_choice::health:
            return static_cast<float>(enemy.health) + turn * 0.05f - (enemy.current ? 15.0f : 0.0f);
        case target_choice::looking:
        {
            // Whoever looks more than 60 degrees away is no danger yet, however far it is turned.
            const auto aimed = std::isfinite(enemy.their_angle) ? std::clamp(enemy.their_angle, 0.0f, 60.0f) : 60.0f;
            const auto shooting = enemy.just_fired && aimed < 20.0f ? 20.0f : 0.0f;
            return aimed - shooting + turn * 0.1f - (enemy.current ? 12.0f : 0.0f);
        }
        case target_choice::distance:
            return enemy.distance * (enemy.current ? 0.75f : 1.0f) + enemy.angle * 0.5f;
        default:
            return turn * (enemy.current ? 0.6f : 1.0f);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Fire on the floor.

// Closer than this to a flame hurts: a flame is about 30 units wide to each side and the player 16. The rest is margin,
// the exact numbers are the server's.
inline constexpr float k_fire_reach = 56.0f;
// Ways keep this far away.
inline constexpr float k_fire_clear = 76.0f;

// How far feet at `point` are from the nearest flame that can reach them. Fire on another floor does not count.
[[nodiscard]] inline float fire_distance(const foundation::vec3& point,
                                         const std::span<const foundation::vec3> flames) noexcept
{
    auto nearest = std::numeric_limits<float>::max();
    for (const auto& flame : flames)
        if (flame.z > point.z - 64.0f && flame.z < point.z + 72.0f)
            nearest = std::min(nearest, std::hypot(flame.x - point.x, flame.y - point.y));
    return nearest;
}

// The direction of the shortest walk out of a fire. When no way leads out, the one that gets furthest from the flames;
// zero when every way is blocked. Among equally short ones the
// `previous` one wins if it still works, then the one that ends furthest from the flames.
template<typename walkable_fn>
[[nodiscard]] foundation::vec3 way_out_of_fire(const foundation::vec3& feet, const foundation::vec3& previous,
                                               const std::span<const foundation::vec3> flames, walkable_fn&& walkable)
{
    constexpr int k_ways = 16;
    foundation::vec3 partly{};
    float partly_room = fire_distance(feet, flames) + 16.0f; // less is not worth moving for
    for (float length = 48.0f; length <= 384.0f; length += 48.0f)
    {
        foundation::vec3 best{};
        float best_score = 0.0f;
        for (int i = 0; i < k_ways; ++i)
        {
            const auto angle = static_cast<float>(i) * 6.2831853f / static_cast<float>(k_ways);
            const foundation::vec3 way{std::cos(angle), std::sin(angle), 0.0f};
            const auto end = feet + way * length;
            const auto room = fire_distance(end, flames);
            if (room < k_fire_clear)
            {
                if (room > partly_room && walkable(end))
                {
                    partly = way;
                    partly_room = room;
                }
                continue;
            }
            const auto score = std::min(room, 300.0f) + (way.dot(previous) > 0.95f ? 400.0f : 0.0f);
            if (score > best_score && walkable(end))
            {
                best = way;
                best_score = score;
            }
        }
        if (best_score > 0.0f)
            return best;
    }
    return partly;
}

// ---------------------------------------------------------------------------------------------------------------------
// Which of two jobs goes first.

// The bonus weapon exists in deathmatch only. Everywhere else its key is the game's drop key. In a fight the tap would
// swap the gun that is shooting.
[[nodiscard]] constexpr bool bonus_tap_allowed(const int game_type, const int game_mode, const bool fighting) noexcept
{
    return game_type == 1 && game_mode == 2 && !fighting;
}

// What the raised scope does now that the fight goes on without, or with another, enemy.
enum class scope_move
{
    keep,      // the same enemy, or it only just went out of sight
    take_over, // the next enemy is already there: stay scoped for it
    leave
};
[[nodiscard]] constexpr scope_move scope_after(const std::uintptr_t scoped_for, const std::uintptr_t fighting,
                                               const bool scoped_for_alive,
                                               const std::chrono::milliseconds since_seen) noexcept
{
    if (!scoped_for || fighting == scoped_for)
        return scope_move::keep;
    if (fighting)
        return scope_move::take_over;
    return scoped_for_alive && since_seen < std::chrono::milliseconds(800) ? scope_move::keep : scope_move::leave;
}

// ---------------------------------------------------------------------------------------------------------------------
// Key sequences: "B 4 2 B" -> virtual keys.

// Windows virtual-key code of one token: a letter or digit, F1..F24, or a named key. 0 for an unknown token.
[[nodiscard]] inline std::uint16_t key_from_token(std::string_view token) noexcept
{
    std::string upper;
    upper.reserve(token.size());
    for (const auto c : token)
        upper.push_back(static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    if (upper.size() == 1)
    {
        const auto c = upper[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return static_cast<std::uint16_t>(c);
        return 0;
    }
    if (upper.size() >= 2 && upper[0] == 'F')
    {
        int number = 0;
        for (std::size_t i = 1; i < upper.size(); ++i)
        {
            if (upper[i] < '0' || upper[i] > '9')
                return 0;
            number = number * 10 + (upper[i] - '0');
        }
        return number >= 1 && number <= 24 ? static_cast<std::uint16_t>(0x70 + number - 1) : 0;
    }
    struct named
    {
        std::string_view name;
        std::uint16_t key;
    };
    static constexpr named k_names[]{{"ENTER", 0x0D}, {"ESC", 0x1B},   {"ESCAPE", 0x1B},   {"SPACE", 0x20},
                                     {"TAB", 0x09},   {"SHIFT", 0x10}, {"CTRL", 0x11},     {"ALT", 0x12},
                                     {"NUM0", 0x60},  {"NUM1", 0x61},  {"NUM2", 0x62},     {"NUM3", 0x63},
                                     {"NUM4", 0x64},  {"NUM5", 0x65},  {"NUM6", 0x66},     {"NUM7", 0x67},
                                     {"NUM8", 0x68},  {"NUM9", 0x69},  {"BACKSPACE", 0x08}};
    for (const auto& entry : k_names)
        if (upper == entry.name)
            return entry.key;
    return 0;
}

// Splits on spaces and commas. Unknown tokens make the whole sequence invalid (empty), so a typo never presses a
// different key than intended.
[[nodiscard]] inline std::vector<std::uint16_t> parse_key_sequence(std::string_view text)
{
    std::vector<std::uint16_t> keys;
    std::size_t at = 0;
    while (at < text.size())
    {
        while (at < text.size() && (text[at] == ' ' || text[at] == ',' || text[at] == '\t'))
            ++at;
        const auto start = at;
        while (at < text.size() && text[at] != ' ' && text[at] != ',' && text[at] != '\t')
            ++at;
        if (start == at)
            continue;
        const auto key = key_from_token(text.substr(start, at - start));
        if (!key)
            return {};
        keys.push_back(key);
    }
    return keys;
}

// Buying. A preset lists items by their buy-menu code (the digits pressed in the menu: "42" is the second rifle,
// "25" the fifth pistol-slot... whatever the game's wheel shows), each for one side or both and with a money
// condition. Every item that applies is bought in one visit to the menu (armour and a gun), or one of them at random.

struct buy_entry
{
    bool enabled{};
    std::string_view code{};
    int side{};       // 0 both, 1 T, 2 CT
    int money_rule{}; // 0 any amount, 1 less than `money`, 2 at least `money`
    int money{};
};

// One or two digits 1-9: the category and the item in it.
[[nodiscard]] inline bool buy_code_valid(const std::string_view code) noexcept
{
    if (code.empty() || code.size() > 2)
        return false;
    return std::ranges::all_of(code, [](const char c) { return c >= '1' && c <= '9'; });
}

// team: 2 T, 3 CT.
[[nodiscard]] inline bool buy_entry_applies(const buy_entry& entry, const int team, const int money) noexcept
{
    if (!entry.enabled || !buy_code_valid(entry.code))
        return false;
    if ((entry.side == 1 && team != 2) || (entry.side == 2 && team != 3))
        return false;
    if (entry.money_rule == 1 && money >= entry.money)
        return false;
    if (entry.money_rule == 2 && money < entry.money)
        return false;
    return true;
}

// The keys to press: the menu key, the codes of the items that apply (or one of them, picked by `pick` in [0, 1)),
// the menu key again to close it. Empty when nothing applies.
[[nodiscard]] inline std::vector<std::uint16_t> buy_keys(std::span<const buy_entry> entries, const int team,
                                                         const int money, const bool random_one, const float pick,
                                                         const std::uint16_t menu_key)
{
    std::vector<const buy_entry*> chosen;
    for (const auto& entry : entries)
        if (buy_entry_applies(entry, team, money))
            chosen.push_back(&entry);
    if (chosen.empty() || !menu_key)
        return {};
    if (random_one)
    {
        const auto index = std::min(static_cast<std::size_t>(std::max(pick, 0.0f) * static_cast<float>(chosen.size())),
                                    chosen.size() - 1);
        chosen = {chosen[index]};
    }
    std::vector<std::uint16_t> keys{menu_key};
    for (const auto* entry : chosen)
        for (const auto c : entry->code)
            keys.push_back(static_cast<std::uint16_t>(c));
    keys.push_back(menu_key);
    return keys;
}

// Deathmatch: the buy menu works while the respawn protection lasts and the player has not moved. Whatever the
// random-weapons setting, a player who spawned with a main weapon already has one (the game hands the last bought gun
// out again, or a random one); a pistol-only spawn (the first life after warmup, say) is when to buy.
[[nodiscard]] inline bool deathmatch_should_buy(const bool immune, const bool moved, const bool has_main_weapon)
{
    return immune && !moved && !has_main_weapon;
}

// The weapon types that count as a main weapon (CSWeaponType: SMG, rifle, shotgun, sniper rifle, machine gun).
[[nodiscard]] constexpr bool main_weapon_type(const std::uint32_t type) noexcept
{
    return type >= 2 && type <= 6;
}

// ---------------------------------------------------------------------------------------------------------------------
// Recorded routes.

struct recorded_point
{
    enum : std::uint8_t
    {
        jump = 1,
        duck = 2,
        use = 4,
    };
    foundation::vec3 position{};
    std::uint8_t flags{};
};

struct recording
{
    std::string map{};
    int team{};
    std::vector<recorded_point> points{};
};

// A point is kept when the player has moved this far from the last kept one, or when the jump/duck/use state changes.
[[nodiscard]] inline bool should_record(const recorded_point& last, const recorded_point& next,
                                        const float spacing = 24.0f) noexcept
{
    const auto moved = std::hypot(next.position.x - last.position.x, next.position.y - last.position.y);
    return moved >= spacing || std::abs(next.position.z - last.position.z) >= 24.0f || next.flags != last.flags;
}

// Where a jump that starts at `takeoff` comes down: the first point back on a floor after one in the air. Floors are
// asked of `on_floor(position)`; a surface it does not know (a crate) is told by two level steps in a row, which an arc
// never has. Empty when the point starts no jump, or the player never left the ground.
template<class OnFloor>
[[nodiscard]] std::optional<std::size_t> jump_landing(std::span<const recorded_point> points,
                                                      const std::size_t takeoff, OnFloor&& on_floor)
{
    constexpr std::size_t k_longest = 40; // points; a jump covers about 10, a long drop some more
    constexpr float k_level = 2.0f;
    if (takeoff >= points.size() || !(points[takeoff].flags & recorded_point::jump))
        return std::nullopt;
    bool airborne = false;
    const auto last = std::min(points.size(), takeoff + 1 + k_longest);
    for (auto i = takeoff + 1; i < last; ++i)
    {
        const auto& position = points[i].position;
        if (on_floor(position))
        {
            if (airborne)
                return i;
            if (!(points[i].flags & recorded_point::jump))
                return std::nullopt; // the key was pressed, the feet stayed down
            continue;
        }
        airborne = true;
        if (i >= takeoff + 3 && std::abs(position.z - points[i - 1].position.z) < k_level &&
            std::abs(points[i - 1].position.z - points[i - 2].position.z) < k_level)
            return i;
    }
    return std::nullopt;
}

// Plain text: a header line, then one point per line ("x y z flags"). Readable and diff-friendly.
[[nodiscard]] inline std::string serialize(const recording& value)
{
    std::ostringstream out;
    out.precision(7);
    out << "vesta-route 1 " << value.map << ' ' << value.team << ' ' << value.points.size() << '\n';
    for (const auto& point : value.points)
        out << point.position.x << ' ' << point.position.y << ' ' << point.position.z << ' '
            << static_cast<int>(point.flags) << '\n';
    return out.str();
}

[[nodiscard]] inline std::optional<recording> parse_recording(std::string_view text)
{
    std::istringstream in{std::string{text}};
    std::string magic;
    int version{};
    recording value{};
    std::size_t count{};
    if (!(in >> magic >> version >> value.map >> value.team >> count) || magic != "vesta-route" || version != 1 ||
        count > 100000)
        return std::nullopt;
    value.points.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        recorded_point point{};
        int flags{};
        if (!(in >> point.position.x >> point.position.y >> point.position.z >> flags) || flags < 0 || flags > 7 ||
            !std::isfinite(point.position.x) || !std::isfinite(point.position.y) || !std::isfinite(point.position.z))
            return std::nullopt;
        point.flags = static_cast<std::uint8_t>(flags);
        value.points.push_back(point);
    }
    if (value.points.size() < 2)
        return std::nullopt;
    return value;
}
} // namespace features::misc::walk_logic
