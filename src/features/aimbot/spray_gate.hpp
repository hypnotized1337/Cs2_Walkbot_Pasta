#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>

namespace features::aimbot
{
// Shots of the next burst: a quarter more or less than asked for, so no two are alike. 0 is no limit. `chance` is 0..1.
[[nodiscard]] inline int burst_shots(const int shots, const float chance) noexcept
{
    if (shots <= 0)
        return 0;
    return std::max(1, static_cast<int>(std::lround(static_cast<float>(shots) * (0.75f + 0.5f * chance))));
}

// When a held spray starts, keeps going and lets go, from the aim's error alone. Free of game state so it can be
// driven directly.
class spray_gate
{
public:
    using clock = std::chrono::steady_clock;

    struct sample
    {
        bool locked{};      // a fresh lock with a hand that is steering
        float error{};      // degrees between the predicted impact and the aimed point
        float target_size{}; // degrees the aimed hitbox covers at its distance
        float start_error{};
        float keep_error{};
        std::chrono::milliseconds settle{};
    };

    enum class verdict
    {
        off,      // no spray; the per-shot trigger may work
        settling, // on target, waiting out the settle window
        hold,     // the trigger is (or goes) down
    };

    verdict update(const sample& in, const clock::time_point now)
    {
        if (!in.locked || !std::isfinite(in.error))
        {
            reset();
            return verdict::off;
        }
        // A fixed angle is a wall at close range: a head at 100 units is several degrees wide, and a crosshair resting
        // on it was refused for being two degrees from its centre.
        const auto size = std::isfinite(in.target_size) ? std::clamp(in.target_size, 0.0f, 12.0f) : 0.0f;
        const auto start = std::max(in.start_error, size);
        const auto keep = std::max({in.keep_error, in.start_error, size});
        if (m_holding)
        {
            if (in.error <= keep)
            {
                m_over_since = {};
                return verdict::hold;
            }
            if (m_over_since == clock::time_point{})
                m_over_since = now;
            // One kick or a change of direction crosses the limit for a few ticks and comes back. Letting go for that
            // ended the burst and made the next one settle again. A real loss of the target still ends it at once.
            if (in.error <= keep * k_lost_factor && now - m_over_since < k_over_grace)
                return verdict::hold;
            reset();
            return verdict::off;
        }
        // The settle window tolerates the keep error once it has begun; restarting it on every crossing of the start
        // error left a hand hovering around that value waiting for ever.
        const bool settling = m_lock_since != clock::time_point{};
        if (in.error > (settling ? keep : start))
        {
            m_lock_since = {};
            return verdict::off;
        }
        if (!settling)
            m_lock_since = now;
        if (now - m_lock_since < in.settle || in.error > start)
        {
            // Settled but still outside the start error: hand the trigger back instead of holding every shot.
            if (now - m_lock_since >= in.settle + k_over_grace)
                return verdict::off;
            return verdict::settling;
        }
        m_holding = true;
        m_over_since = {};
        return verdict::hold;
    }

    void reset() noexcept
    {
        m_holding = false;
        m_lock_since = {};
        m_over_since = {};
    }

private:
    static constexpr auto k_over_grace = std::chrono::milliseconds(120);
    static constexpr float k_lost_factor = 2.5f;
    bool m_holding{};
    clock::time_point m_lock_since{};
    clock::time_point m_over_since{};
};
} // namespace features::aimbot
