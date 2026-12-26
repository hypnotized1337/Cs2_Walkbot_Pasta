#pragma once

#include <features/misc/walk_bot_logic.hpp>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace features::misc
{
// The live ammo of every firearm the player carries. Every feature that changes to a gun (Auto Weapon Switch, the knife,
// Auto Health Shot, Rear Defense, Auto Scope) chooses from this one record. A dropped gun leaves it and a bonus weapon
// enters it with the next read; death or a new pawn empties it. Any thread may call it.
class gun_record_t
{
public:
    [[nodiscard]] std::vector<walk_logic::carried_gun> read();
    // Whether a health shot is carried. True when the inventory cannot be read: trying the key is the old way to know.
    [[nodiscard]] bool may_have_health_shot();

private:
    std::mutex m_mutex{};
    std::vector<walk_logic::carried_gun> m_guns{};
    std::uintptr_t m_pawn{};
    bool m_known{};
    bool m_health_shot{};
    std::chrono::steady_clock::time_point m_read_at{};
};

[[nodiscard]] gun_record_t& gun_record();

// The gun to take in hand now, and the key of its slot.
struct gun_choice
{
    std::uintptr_t weapon{}; // 0 when no gun is known; the key is then the main slot
    std::uint16_t key{};
    bool main{true};
};
[[nodiscard]] gun_choice best_gun();
} // namespace features::misc
