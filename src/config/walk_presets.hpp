#pragma once

#include <config/misc.hpp>

#include <tuple>

namespace config
{
// Ready-made walk bot behaviour. A preset owns the fighting style only: routes, automation, colors and keys stay the
// user's. The menu shows the preset the settings match, so changing any of them by hand turns it into "Custom" and
// nothing extra is stored.
enum class walk_preset : int
{
    custom = 0,
    legit,
    medium,
    rage
};

[[nodiscard]] inline general_profile::walk_bot with_preset(general_profile::walk_bot walk, const walk_preset preset)
{
    using part = combat_profile::aim_part;
    if (preset == walk_preset::custom)
        return walk;
    const auto pick = [preset](const auto legit, const auto medium, const auto rage)
    { return preset == walk_preset::legit ? legit : preset == walk_preset::medium ? medium : rage; };

    walk.look = true;
    walk.aim = true;
    walk.autofire = true;
    walk.react_to_hits = true;
    walk.aim_body_lethal = true;
    walk.hunt = pick(false, false, true);
    walk.aim_speed = pick(0.7f, 1.2f, 2.5f);
    walk.aim_smoothing = pick(60, 25, 0);
    walk.aim_jitter = pick(0.2f, 0.1f, 0.0f);
    walk.aim_reaction_ms = pick(240, 120, 0);
    walk.aim_hitboxes = pick(part::head | part::body, part::head | part::body, static_cast<int>(part::head));
    walk.aim_multipoint = pick(false, false, true);
    walk.aim_prediction = pick(false, true, true);
    walk.aim_prediction_max_ms = 40;
    walk.autofire_spray = pick(false, true, true);
    walk.spray_settle_ms = pick(120, 60, 0);
    walk.spray_start_error = pick(1.0f, 1.5f, 2.5f);
    walk.spray_keep_error = pick(2.0f, 3.0f, 4.5f);
    walk.rear_defense = pick(false, false, true);
    walk.rear_defense_distance = pick(400.0f, 600.0f, 1500.0f);
    walk.rear_defense_fov = pick(90.0f, 120.0f, 180.0f);
    walk.rear_defense_smoothing = pick(60, 25, 0);
    return walk;
}

[[nodiscard]] inline walk_preset current_preset(const general_profile::walk_bot& walk)
{
    const auto style = [](const general_profile::walk_bot& w)
    {
        return std::tie(w.look, w.aim, w.autofire, w.react_to_hits, w.aim_body_lethal, w.hunt, w.aim_speed,
                        w.aim_smoothing, w.aim_jitter, w.aim_reaction_ms, w.aim_hitboxes, w.aim_multipoint,
                        w.aim_prediction, w.aim_prediction_max_ms, w.autofire_spray, w.spray_settle_ms,
                        w.spray_start_error, w.spray_keep_error, w.rear_defense, w.rear_defense_distance,
                        w.rear_defense_fov, w.rear_defense_smoothing);
    };
    for (const auto preset : {walk_preset::legit, walk_preset::medium, walk_preset::rage})
    {
        const auto wanted = with_preset(walk, preset);
        if (style(wanted) == style(walk))
            return preset;
    }
    return walk_preset::custom;
}
} // namespace config
