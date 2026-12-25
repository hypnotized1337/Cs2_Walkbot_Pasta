#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace features::aimbot
{
// Sub-tick click rules. CS2 drops clicks that repeat inside one 64-tick frame (~15.6 ms), and a semi-auto shot is only
// valid on the server once the gun's full cycle time has elapsed on the server clock. The client reports ready on the
// first tick boundary, so a click on that exact tick can land one frame early and be voided. This cadence keeps the
// button down for one full frame, leaves two full frames between clicks, and rounds every follow-up up to whole frames
// plus two spare frames for server tick rounding and command jitter.
class pistol_cadence
{
public:
    using clock = std::chrono::steady_clock;
    static constexpr auto k_tick = std::chrono::microseconds(15625);
    static constexpr auto k_min_click_gap = std::chrono::milliseconds(32);
    static constexpr auto k_release_gap = std::chrono::milliseconds(32);
    static constexpr auto k_ready_guard = std::chrono::microseconds(15625);
    static constexpr auto k_min_hold = std::chrono::milliseconds(16);

    void reset() noexcept
    {
        m_press_after = {};
        m_last_up = {};
        m_ready_since = {};
        m_was_down = false;
    }

    // The button went down for a click. Even a lost click waits two frames before another down edge is allowed.
    void note_down(const clock::time_point now) noexcept
    {
        m_was_down = true;
        m_press_after = std::max(m_press_after, now + k_min_click_gap);
    }

    void note_up(const clock::time_point now) noexcept
    {
        m_last_up = now;
        m_was_down = false;
    }

    // A new shot in the pawn's shot counter. The next click waits for the gun cycle rounded up to whole frames, plus
    // two frames for server tick rounding and command jitter.
    void note_shot(const clock::time_point now, const float cycle_time) noexcept
    {
        m_press_after = std::max(m_press_after, now + shot_interval(cycle_time));
    }

    [[nodiscard]] static clock::duration shot_interval(const float cycle_time) noexcept
    {
        const auto seconds = std::isfinite(cycle_time) && cycle_time > 0.0f ? cycle_time : 0.15f;
        const auto frames = static_cast<std::int64_t>(std::ceil(seconds / 0.015625f)) + 2;
        return k_tick * std::max<std::int64_t>(frames, 2);
    }

    [[nodiscard]] bool should_press(const bool weapon_ready, const bool button_down,
                                    const clock::time_point now) noexcept
    {
        if (m_was_down && !button_down)
            m_last_up = now;
        m_was_down = button_down;
        if (button_down)
        {
            m_ready_since = {};
            return false;
        }
        if (!weapon_ready)
        {
            m_ready_since = {};
            return false;
        }
        if (m_ready_since == clock::time_point{})
            m_ready_since = now;
        return now >= m_press_after &&
               (m_last_up == clock::time_point{} || now - m_last_up >= k_release_gap) &&
               now - m_ready_since >= k_ready_guard;
    }

private:
    clock::time_point m_press_after{};
    clock::time_point m_last_up{};
    clock::time_point m_ready_since{};
    bool m_was_down{};
};

// Whether the last shot's accuracy loss has worn off enough to hit someone at `distance`. `penalty` is that loss as
// units of miss per unit of distance; running or jumping is not part of it, because waiting does not cure those. Up
// close a pistol fires at its full rate; further away it waits until it can hit a body again. The longest wait scales
// with the gun's cycle time (150 ms floor, 1 s ceiling), so a fast pistol keeps most of its rate and a slow gun such
// as the Deagle does not send its second shot while the first is still inaccurate. No enemy near the crosshair
// (distance 0) means full rate.
[[nodiscard]] inline bool pistol_settled(const float penalty, const float distance,
                                         const std::chrono::steady_clock::duration ready_for,
                                         const float cycle_time) noexcept
{
    constexpr auto k_max_miss = 6.0f; // units, about half a torso
    constexpr auto k_min_wait = std::chrono::milliseconds(150);
    constexpr auto k_max_wait = std::chrono::milliseconds(1000);
    const auto seconds = std::isfinite(cycle_time) && cycle_time > 0.0f ? cycle_time : 0.15f;
    const auto wait = std::clamp(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                     std::chrono::duration<float>(seconds * 4.0f)),
                                 std::chrono::duration_cast<std::chrono::steady_clock::duration>(k_min_wait),
                                 std::chrono::duration_cast<std::chrono::steady_clock::duration>(k_max_wait));
    return !(penalty * distance > k_max_miss) || ready_for >= wait;
}
} // namespace features::aimbot
