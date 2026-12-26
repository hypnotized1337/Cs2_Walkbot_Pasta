#include <stdafx.hpp>
#include <features/misc/gun_record.hpp>
#include <features/misc/misc.hpp>
#include <config/settings.hpp>
#include <foundation/identity.hpp>
#include <game/memory/bound_services.hpp>
#include <game/state/constants.hpp>
#include <game/state/services.hpp>

#include <algorithm>
#include <array>
#include <optional>

namespace features::misc
{
namespace
{
struct inventory
{
    std::vector<walk_logic::carried_gun> guns{};
    bool health_shot{};
};

// m_hMyWeapons is the inventory the game itself switches from. Empty when it cannot be read.
[[nodiscard]] std::optional<inventory> read_inventory(const std::uintptr_t pawn)
{
    const auto& process = game::bound_memory().process;
    const auto services = process.load<std::uintptr_t>(pawn + SCHEMA("C_BasePlayerPawn", "m_pWeaponServices"_id));
    if (!services)
        return std::nullopt;
    const auto list = services + SCHEMA("CPlayer_WeaponServices", "m_hMyWeapons"_id);
    const auto count = std::clamp(process.load<std::int32_t>(list), 0, 16);
    const auto handles = process.load<std::uintptr_t>(list + 8);
    std::array<std::uint32_t, 16> held{};
    if (count <= 0 || !handles || !process.copy(handles, held.data(), static_cast<std::size_t>(count) * 4))
        return std::nullopt;

    const auto reserve_offset = SCHEMA("C_BasePlayerWeapon", "m_pReserveAmmo"_id);
    inventory result{};
    for (int i = 0; i < count; ++i)
    {
        const auto weapon = game::entity_index().lookup(held[static_cast<std::size_t>(i)]);
        if (!weapon)
            continue;
        const auto vdata = process.load<std::uintptr_t>(weapon + SCHEMA("C_BaseEntity", "m_nSubclassID"_id) + 0x8);
        if (!vdata)
            continue;
        const auto type = process.load<std::uint32_t>(vdata + SCHEMA("CCSWeaponBaseVData", "m_WeaponType"_id));
        result.health_shot = result.health_shot || type == game::rules::healthshot;
        if (!game::rules::is_firearm(type))
            continue;
        walk_logic::carried_gun gun{};
        gun.id = weapon;
        gun.type = type;
        gun.main = type != game::rules::sidearm;
        gun.clip = process.load<std::int32_t>(weapon + SCHEMA("C_BasePlayerWeapon", "m_iClip1"_id));
        const auto full = process.load<std::int32_t>(vdata + SCHEMA("CBasePlayerWeaponVData", "m_iMaxClip1"_id));
        gun.max_clip = full > 0 && full < 1000 ? full : 0;
        gun.reloading = process.load<bool>(weapon + SCHEMA("C_CSWeaponBase", "m_bInReload"_id));
        const auto rounds = reserve_offset > 0 ? process.load<std::int32_t>(weapon + reserve_offset) : -1;
        gun.reserve = rounds >= 0 && rounds < 1000 ? rounds : -1;
        result.guns.push_back(gun);
    }
    return result;
}
} // namespace

gun_record_t& gun_record()
{
    static gun_record_t instance;
    return instance;
}

std::vector<walk_logic::carried_gun> gun_record_t::read()
{
    const auto now = std::chrono::steady_clock::now();
    const auto pawn = game::local_player().alive() ? game::local_player().pawn() : 0;
    std::scoped_lock lock(m_mutex);
    if (!pawn || pawn != m_pawn)
    {
        m_guns.clear();
        m_known = false;
        m_read_at = {};
        m_pawn = pawn;
    }
    if (!pawn || now - m_read_at < std::chrono::milliseconds(4))
        return m_guns;
    if (auto carried = read_inventory(pawn))
    {
        m_guns = std::move(carried->guns);
        m_health_shot = carried->health_shot;
        m_known = true;
        m_read_at = now;
    }
    // A read that fails now and then keeps the last good one; for longer than that it says nothing any more.
    else if (now - m_read_at > std::chrono::milliseconds(500))
    {
        m_guns.clear();
        m_known = false;
    }
    return m_guns;
}

bool gun_record_t::may_have_health_shot()
{
    (void)read();
    std::scoped_lock lock(m_mutex);
    return !m_known || m_health_shot;
}

gun_choice best_gun()
{
    const auto snapshot = config::get_runtime_snapshot();
    const config::general_profile::walk_bot::auto_weapon_switch_settings defaults{};
    const auto& cfg = snapshot ? snapshot->general.m_walk_bot.auto_weapon_switch : defaults;
    const auto slot = [&](const bool main) -> std::uint16_t
    {
        // Virtual keys 1..6 are mouse buttons; a slot key is a keyboard press.
        const auto bound = main ? cfg.primary_slot : cfg.pistol_slot;
        return static_cast<std::uint16_t>(cfg.enabled && bound > 6 && bound < 256 ? bound : main ? '1' : '2');
    };
    const auto guns = gun_record().read();
    const auto* gun = walk_logic::choose_gun(guns, cfg.enabled && cfg.switch_back_ms > 0, auto_bonus().bonus_weapon());
    if (!gun)
        return {0, slot(true), true};
    return {gun->id, slot(gun->main), gun->main};
}
} // namespace features::misc
