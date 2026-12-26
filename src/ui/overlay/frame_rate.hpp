#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace ui
{
// The game's frame rate from its own frame counter, read twice a second. Free of game state so the checks can drive it.
class game_frame_rate
{
public:
    // `count` is the game's frame counter and `seconds` the time since the last call. Empty until two readings fit
    // together: after a new map or a restart of the game the counter starts over, and a frozen game draws nothing.
    std::optional<int> update(const std::uint32_t count, const double seconds) noexcept
    {
        const auto drawn = count - m_count;
        const bool usable = m_primed && count > m_count && seconds > 0.0;
        m_count = count;
        m_primed = true;
        m_value.reset();
        if (usable)
            if (const auto rate = static_cast<double>(drawn) / seconds; rate < k_highest)
                m_value = static_cast<int>(std::lround(rate));
        return m_value;
    }
    void reset() noexcept { *this = {}; }
    [[nodiscard]] std::optional<int> value() const noexcept { return m_value; }

private:
    static constexpr double k_highest = 5000.0; // more is not a frame counter
    std::uint32_t m_count{};
    bool m_primed{};
    std::optional<int> m_value{};
};
} // namespace ui
