// Checks that need no game and no window: the walk bot's pure decisions and the config's save and load.
//
//   build/bin/pasta_checks.exe        prints one line per check; the exit code is the number of failures
//
// It links the product's compiled objects. The user's config files and registry values are
// never touched: settings live in memory, and the config library works in a folder of its own under %TEMP%.
#include <stdafx.hpp>
#include <config/library.hpp>
#include <config/settings.hpp>
#include <config/walk_presets.hpp>
#include <diagnostics/log_directory.hpp>
#include <features/aimbot/spray_gate.hpp>
#include <features/misc/walk_bot_logic.hpp>
#include <ui/overlay/frame_rate.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <features/visuals/event_log.hpp>
#include <game/state/constants.hpp>
#include <render/text/localization.hpp>
#include <simulation/aim_parts.hpp>
#include <ui/menu/page_tips.hpp>

namespace ui
{
// The library's test door: a folder for this process only. set_folder() would store the choice for the user.
struct menu_render_test_access
{
    static void set_folder(config::config_library& library, std::filesystem::path folder)
    {
        library.m_folder_read = true;
        library.m_folder = std::move(folder);
    }
};
} // namespace ui

namespace
{
int g_failed = 0;

void check(const char* name, const bool ok)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name);
    g_failed += ok ? 0 : 1;
}

using namespace std::chrono_literals;
void check_unsaved_changes()
{
    std::error_code error{};
    const auto folder = std::filesystem::temp_directory_path() / L"pasta-checks";
    std::filesystem::remove_all(folder, error);
    std::filesystem::create_directories(folder, error);
    config::config_library library{};
    ui::menu_render_test_access::set_folder(library, folder);
    auto& crosshair = config::visual_settings.m_crosshair;
    const auto before = crosshair;
    const auto edited = [&]
    {
        std::this_thread::sleep_for(520ms); // it looks twice a second
        return library.active_edited();
    };
    check("configs: nothing in use, nothing unsaved", !library.active_edited());
    check("configs: just saved, nothing unsaved",
          library.save_current_as("one") == config::config_library::outcome::done && !edited());
    crosshair.enabled = !crosshair.enabled;
    check("configs: a changed setting is unsaved", edited());
    check("configs: overwriting saves it",
          library.overwrite(library.entries().front()) == config::config_library::outcome::done && !edited());
    crosshair.enabled = !crosshair.enabled;
    const auto changed = edited();
    crosshair.enabled = !crosshair.enabled;
    check("configs: changing it back is no change", changed && !edited());
    crosshair = before;
    std::filesystem::remove_all(folder, error);
}

void check_automations()
{
    using namespace features::misc::walk_logic;
    check("reload: under half, with rounds left", wants_reload(10, 30, 90) && wants_reload(0, 30) &&
                                                      !wants_reload(15, 30, 90) && !wants_reload(0, 30, 0));
    check("reload: a machine gun is watched longer",
          reload_seconds(game::rules::lmg) > reload_seconds(game::rules::rifle) &&
              reload_seconds(game::rules::rifle) > reload_seconds(game::rules::sidearm));
    check("bonus: deathmatch only, and not in a fight",
          bonus_tap_allowed(1, 2, false) && !bonus_tap_allowed(1, 2, true) && !bonus_tap_allowed(0, 1, false) &&
              !bonus_tap_allowed(0, 0, false) && !bonus_tap_allowed(1, 0, false));
    check("scope: stays for the same enemy and the next one",
          scope_after(1, 1, true, 0ms) == scope_move::keep && scope_after(1, 2, false, 0ms) == scope_move::take_over);
    check("scope: waits a moment for a living enemy, not for a dead one",
          scope_after(1, 0, true, 500ms) == scope_move::keep && scope_after(1, 0, true, 900ms) == scope_move::leave &&
              scope_after(1, 0, false, 300ms) == scope_move::leave);
}

void check_texts()
{
    using render::localization::translated;
    int missing = 0;
    for (const auto* text : ui::menu::tips::all_texts())
        if (*text != '\0' && !translated(text))
        {
            std::printf("      no Russian text: %s\n", text);
            ++missing;
        }
    check("texts: every tooltip has a Russian version", missing == 0);

    namespace group = game::rules::hitgroup;
    using features::visuals::describe_hit;
    const auto plain = [](const features::visuals::hit_report& hit)
    {
        auto text = describe_hit(hit);
        std::erase(text, features::visuals::k_event_mark);
        return text;
    };
    auto& language = config::general_settings.language;
    const auto before = language;
    language = 0;
    check("hit log: place, grenade, and neither",
          plain({"Bob", group::stomach, nullptr, 86, 0}) == "Hit Bob in the stomach for 86 damage (0 health left)" &&
              plain({"Bob", group::head, "HE Grenade", 8, 91}) ==
                  "Hurt Bob with HE Grenade for 8 damage (91 health left)" &&
              plain({"", -1, nullptr, 20, 80}) == "Hit an enemy for 20 damage (80 health left)");
    check("hit log: a player name cannot break the message",
          plain({"{0}\x02{9}", group::head, nullptr, 1, 99}) == "Hit {0}{9} in the head for 1 damage (99 health left)" &&
              std::ranges::count(describe_hit({"a\x02", 1, nullptr, 1, 1}), features::visuals::k_event_mark) == 8);
    language = 1;
    bool russian = true;
    for (int part = -1; part <= group::neck; ++part)
        russian = russian && plain({"Bob", part, nullptr, 5, 95}).starts_with("Попадание: Bob");
    check("hit log: Russian", russian && plain({"Bob", -1, "Molotov", 5, 95}).starts_with("Молик: Bob"));
    language = before;

    auto& log = config::general_settings.m_event_log;
    const auto saved = log;
    log.position = 1;
    auto json = nlohmann::json::parse(config::build_config_json().dump());
    log.position = 0;
    config::apply_config_json(json);
    check("hit log: the corner survives save and load", log.position == 1);
    log = saved;

    auto& profile = config::general_settings.m_watermark.show_profile;
    const bool off = !profile;
    profile = true;
    json = nlohmann::json::parse(config::build_config_json().dump());
    profile = false;
    config::apply_config_json(json);
    check("watermark: the profile is off by default and survives save and load", off && profile);
    profile = false;
}

void check_guns()
{
    using features::misc::walk_logic::back_to_main;
    using features::misc::walk_logic::carried_gun;
    using features::misc::walk_logic::choose_gun;
    const auto pick = [](const int main_clip, const int pistol_clip, const bool returns = true, const int reserve = 90)
    {
        const std::vector<carried_gun> guns{{2, false, pistol_clip, 12, 24}, {1, true, main_clip, 30, reserve}};
        return choose_gun(guns, returns)->id;
    };
    check("guns: the main weapon when it is well loaded", pick(30, 12) == 1 && pick(6, 12) == 1);
    check("guns: the pistol when the main weapon is empty or nearly", pick(0, 12) == 2 && pick(3, 12) == 2);
    check("guns: both empty means the main weapon", pick(0, 0) == 1);
    check("guns: a few rounds beat none", pick(3, 0) == 1 && pick(0, 1) == 2);
    check("guns: without a way back a main weapon that can reload is taken",
          pick(0, 12, false) == 1 && pick(0, 12, false, 0) == 2);
    const std::vector<carried_gun> awp{{1, true, 1, 5, 30}, {2, false, 12, 12, 24}}, pistol{{2, false, 0, 12, 24}};
    check("guns: one round in a sniper rifle is enough", choose_gun(awp, true)->id == 1);
    check("guns: a lone pistol, or nothing", choose_gun(pistol, true)->id == 2 && choose_gun({}, true) == nullptr);
    // A pistol picked up as a bonus weapon is a sidearm, not a main weapon, and the better-loaded sidearm wins.
    const std::vector<carried_gun> bonus_pistol{{2, false, 20, 20, 60}, {3, false, 12, 12, 24}};
    check("guns: two sidearms use the better loaded one", choose_gun(bonus_pistol, true)->id == 2);

    const std::vector<carried_gun> dry{{1, true, 0, 30, 90}, {2, false, 12, 12, 24}};
    const std::vector<carried_gun> spent{{1, true, 0, 30, 0}, {2, false, 12, 12, 24}};
    check("switch back: soon after the last enemy", back_to_main(dry, 2, 150ms, 800ms, 800ms));
    check("switch back: not in a fight, not too early, not when off",
          !back_to_main(dry, 2, 100ms, 5000ms, 800ms) && !back_to_main(dry, 2, 5000ms, 700ms, 800ms) &&
              !back_to_main(dry, 2, 5000ms, 5000ms, 0ms));
    check("switch back: only from the pistol, to a gun with rounds",
          !back_to_main(dry, 1, 5000ms, 5000ms, 800ms) && !back_to_main(spent, 2, 5000ms, 5000ms, 800ms) &&
              !back_to_main(pistol, 2, 5000ms, 5000ms, 800ms));

    using features::misc::walk_logic::bonus_pickup;
    const std::vector<carried_gun> full{{1, true, 30, 30, 90}, {2, false, 20, 20, 60}};
    const std::vector<carried_gun> used_up{{1, true, 30, 30, 90}, {2, false, 0, 20, 0}};
    check("bonus weapon: a pistol stays in hand until its last round",
          back_to_main(full, 2, 5000ms, 5000ms, 800ms) && !back_to_main(full, 2, 5000ms, 5000ms, 800ms, true) &&
              !back_to_main(dry, 2, 5000ms, 5000ms, 800ms, true) &&
              back_to_main(used_up, 2, 5000ms, 5000ms, 800ms, true));
    check("bonus weapon: drawn again after the knife while it is loaded",
          choose_gun(full, true, 2)->id == 2 && choose_gun(full, true, 1)->id == 1 &&
              choose_gun(used_up, true, 2)->id == 1 && choose_gun(full, true, 9)->id == 1);
    check("bonus weapon: a gun change by hand is not a pickup",
          bonus_pickup(false, 700ms) && bonus_pickup(true, 48ms) && !bonus_pickup(true, 400ms));
}

void check_prediction()
{
    features::misc::walk_logic::target_motion motion;
    for (int i = 0; i < 6; ++i)
        motion.observe(1, {250.0f * 0.0156f * i, 0.0f, 0.0f}, {250.0f, 0.0f, 0.0f}, true, 1.0f + 0.0156f * i);
    check("prediction: a steady run is led by its speed", std::abs(motion.displacement(0.1f).x - 25.0f) < 1.0f);
    {
        // The meter on a target that runs straight, and on one that turns round every 200 ms.
        const auto measure = [](const bool turning, const float scale = 1.0f)
        {
            features::misc::walk_logic::target_motion guess;
            features::misc::walk_logic::prediction_meter meter;
            foundation::vec3 at{};
            for (int i = 0; i < 640; ++i)
            {
                const auto speed = turning && (i / 13) % 2 ? -250.0f : 250.0f;
                const auto time = 1.0f + static_cast<float>(i) / 64.0f;
                guess.observe(1, at, {speed, 0.0f, 0.0f}, true, time);
                meter.sample(1, time, at, guess.displacement(0.1f) * scale, 0.1f);
                at.x += speed / 64.0f;
            }
            return meter;
        };
        const auto straight = measure(false), turning = measure(true);
        std::printf("      100 ms ahead: straight run misses %.0f u (%.0f without), A/D strafing %.0f u (%.0f without)\n",
                    straight.with_prediction(), straight.without(), turning.with_prediction(), turning.without());
        check("prediction: the meter sees a good guess", straight.ready() && straight.with_prediction() < 1.0f &&
                                                             std::abs(straight.without() - 25.0f) < 1.0f);
        check("prediction: 100 ms also helps against A/D strafing", turning.with_prediction() < turning.without());
        check("prediction: the meter sees a bad guess", measure(false, -1.0f).with_prediction() > 45.0f);
    }
}

void check_flash()
{
    using features::misc::walk_logic::flash_blind;
    check("flash: full white is blind in both scales", flash_blind(255.0f, false) && flash_blind(1.0f, false));
    check("flash: a weak flash is not", !flash_blind(120.0f, false) && !flash_blind(0.0f, false));
    check("flash: it sees again only when the white is mostly gone", flash_blind(150.0f, true) && !flash_blind(90.0f, true));
    check("flash: a bad read is not blind", !flash_blind(std::numeric_limits<float>::quiet_NaN(), true));
}

void check_targets_and_fire()
{
    using namespace features::misc::walk_logic;
    using foundation::vec3;
    // A: near the crosshair, healthy, looking away. B: far off the crosshair, hurt. C: aims at the player. D: closest.
    const auto pick = [](const target_choice choice, const char fighting = '-')
    {
        const std::pair<char, fight_candidate> all[]{{'A', {3.0f, 900.0f, 100, 120.0f}},
                                                     {'B', {40.0f, 1200.0f, 20, 90.0f}},
                                                     {'C', {30.0f, 1500.0f, 90, 2.0f}},
                                                     {'D', {25.0f, 200.0f, 80, 70.0f}}};
        char best = '-';
        float score = 0.0f;
        for (auto [name, enemy] : all)
        {
            enemy.current = name == fighting;
            if (const auto value = fight_score(choice, enemy); best == '-' || value < score)
            {
                best = name;
                score = value;
            }
        }
        return best;
    };
    check("targets: every rule picks its own enemy",
          pick(target_choice::crosshair) == 'A' && pick(target_choice::health) == 'B' &&
              pick(target_choice::looking) == 'C' && pick(target_choice::distance) == 'D');
    const auto better = [](const target_choice choice, const fight_candidate& a, const fight_candidate& b)
    { return fight_score(choice, a) < fight_score(choice, b); };
    check("targets: a fight goes on when another is only a little better",
          better(target_choice::health, {5, 500, 50, 0, false, true}, {5, 500, 40, 0}) &&
              better(target_choice::looking, {5, 500, 50, 8, false, true}, {5, 500, 50, 1}) &&
              better(target_choice::distance, {5, 500, 50, 0, false, true}, {5, 420, 50, 0}));
    check("targets: but not when it is much better",
          pick(target_choice::health, 'A') == 'B' && pick(target_choice::looking, 'A') == 'C' &&
              pick(target_choice::distance, 'A') == 'D');
    check("targets: the one shooting at the player beats one that only looks",
          better(target_choice::looking, {20, 800, 100, 8, true}, {5, 800, 100, 1}) &&
              !better(target_choice::looking, {20, 800, 100, 80, true}, {5, 800, 100, 1}));
    const auto unread = std::numeric_limits<float>::quiet_NaN();
    check("targets: an unreadable view is no danger",
          better(target_choice::looking, {5, 500, 50, 10}, {5, 500, 50, unread}));

    const std::vector<vec3> flames{{0, 0, 0}, {40, 0, 0}, {80, 0, 0}};
    check("fire: distance counts the nearest flame on this floor",
          std::abs(fire_distance({140, 0, 0}, flames) - 60.0f) < 0.1f && fire_distance({0, 0, 200}, flames) > 1e6f &&
              fire_distance({0, 0, -200}, flames) > 1e6f && fire_distance({0, 0, 0}, {}) > 1e6f);
    const auto anywhere = [](const vec3&) { return true; };
    const auto out = way_out_of_fire({40, 10, 0}, {}, flames, anywhere);
    check("fire: the way out is the short side", out.y > 0.9f);
    const auto south = way_out_of_fire({40, 10, 0}, {}, flames, [](const vec3& end) { return end.y < 0.0f; });
    check("fire: a wall there means the other side", south.y < -0.5f);
    check("fire: it does not turn round halfway", way_out_of_fire({40, 2, 0}, {0, -1, 0}, flames, anywhere).y < -0.9f);
    const auto edge = way_out_of_fire({40, 10, 0}, {}, flames,
                                      [](const vec3& end) { return end.y > 0.0f && end.y < 65.0f && end.x > 0.0f && end.x < 80.0f; });
    check("fire: with no way out it still gets away from the flames", edge.y > 0.3f);
    check("fire: walled in means no way",
          way_out_of_fire({40, 10, 0}, {}, flames, [](const vec3&) { return false; }).length() < 0.1f);
}

void check_smooth()
{
    using namespace features::misc::walk_logic;
    smooth_hand hand;
    float at = 0.0f, last = 0.0f, jolt = 0.0f, furthest = 0.0f, fastest = 0.0f;
    constexpr float dt = 0.004f;
    for (int i = 0; i < 500; ++i)
    {
        const auto step = hand.update({0.0f, 90.0f - at}, 0.2f, 300.0f, dt).y;
        at += step;
        jolt = std::max(jolt, std::abs(step - last));
        fastest = std::max(fastest, step / dt);
        furthest = std::max(furthest, at);
        last = step;
    }
    check("calm: the hand arrives", std::abs(at - 90.0f) < 0.1f);
    check("calm: without swinging past", furthest < 90.5f);
    check("calm: within its top speed", fastest <= 300.5f);
    check("calm: and starts and stops softly", jolt < 0.2f);
    hand.reset();
    at = 0.0f;
    int ticks = 0;
    for (; ticks < 500 && 10.0f - at > 1.5f; ++ticks)
        at += hand.update({0.0f, 10.0f - at}, 0.2f, 300.0f, dt).y;
    check("calm: it is on a near enemy within half a second", ticks < 125);
    check("calm: a held key is not tapped", holds_axis(0.3f, true, 1.0f) && !holds_axis(0.3f, false, 1.0f) &&
                                                !holds_axis(0.3f, true, 0.0f));
    using features::aimbot::burst_shots;
    check("soft spray: bursts vary around the length asked for",
          burst_shots(10, 0.0f) == 8 && burst_shots(10, 0.5f) == 10 && burst_shots(10, 1.0f) == 13);
    check("soft spray: 0 is no limit, 1 still shoots", burst_shots(0, 1.0f) == 0 && burst_shots(1, 0.0f) == 1);
    check("calm: off means nothing changes", strength(false, 80) == 0.0f && strength(true, 50) == 0.5f);
}

void check_logs()
{
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() / std::format("pasta-checks-logs-{}", ::GetCurrentProcessId());
    fs::create_directories(folder);
    const auto put = [&](const std::string& name, const std::size_t bytes = 1)
    { std::ofstream(folder / name) << std::string(bytes, 'x'); };
    const auto there = [&](const char* name) { return fs::exists(folder / name); };
    for (int i = 8; i <= 12; ++i)
        put(std::format("spray-{}.csv", i));
    for (const auto* name : {"spray-notes.csv", "spray-1.txt", "journal.log"})
        put(name);
    diagnostics::keep_newest_files(folder, L"spray-", L".csv", 2, 2);
    check("logs: only so many go at once, the oldest first",
          !there("spray-8.csv") && !there("spray-9.csv") && there("spray-10.csv"));
    diagnostics::keep_newest_files(folder, L"spray-", L".csv", 2, 25);
    diagnostics::keep_newest_files(folder, L"spray-", L".csv", 2, 25);
    check("logs: the newest stay", !there("spray-10.csv") && there("spray-11.csv") && there("spray-12.csv"));
    check("logs: other files are left alone", there("spray-notes.csv") && there("spray-1.txt") && there("journal.log"));

    put("a.log", 100);
    diagnostics::roll_log(folder / "a.log", 100);
    const auto kept = there("a.log");
    put("a.log", 101);
    diagnostics::roll_log(folder / "a.log", 100);
    put("a.log", 150);
    diagnostics::roll_log(folder / "a.log", 100);
    check("logs: a full log moves aside and replaces the one before",
          kept && !there("a.log") && fs::file_size(folder / "a.previous.log") == 150);
    std::error_code error;
    fs::remove_all(folder, error);
}

void check_own_aim()
{
    using part = config::combat_profile::aim_part;
    namespace group = game::rules::hitgroup;
    using features::misc::walk_logic::body_rank;
    using features::misc::walk_logic::follow_time;
    using simulation::aim_part_allowed;
    const auto box = [](const int index)
    {
        game::hitbox_catalog::entry entry{};
        entry.index = index;
        return entry;
    };
    check("own aim: with the head off, neither head nor neck is shot",
          !aim_part_allowed(box(0), group::head, part::body) && !aim_part_allowed(box(1), group::head, part::body) &&
              aim_part_allowed(box(5), group::chest, part::body) && !aim_part_allowed(box(5), group::chest, part::legs));
    check("own aim: with head and body on, both and the neck are",
          aim_part_allowed(box(0), group::head, part::head | part::body) &&
              aim_part_allowed(box(1), group::head, part::head | part::body));
    check("own aim: the middle of the chest comes before the part next to the head",
          body_rank(5) < body_rank(6) && body_rank(4) < body_rank(6) && body_rank(6) < body_rank(2));
    using features::misc::walk_logic::fallback_parts;
    using features::misc::walk_logic::own_aim_parts;
    constexpr auto both = part::head | part::body;
    check("own aim: Avoid One Taps takes the head away until half the health is gone",
          own_aim_parts(both, part::head, true, 100) == part::body && own_aim_parts(both, part::head, true, 51) == part::body &&
              own_aim_parts(both, part::head, true, 50) == both && own_aim_parts(both, part::head, false, 100) == both);
    check("own aim: with only the head selected, Avoid One Taps still lets it shoot",
          own_aim_parts(part::head, part::head, true, 100) == part::head);
    check("own aim: Prefer Body Aim never turns a body shot into a head shot",
          fallback_parts(part::body, both | part::legs, part::head, true) == (part::body | part::legs) &&
              fallback_parts(part::body, both, part::head, false) == both &&
              fallback_parts(part::head, both, part::head, true) == both);
    {
        ui::game_frame_rate rate;
        const auto first = rate.update(1000, 0.5);
        const auto steady = rate.update(1100, 0.5);
        const auto new_map = rate.update(20, 0.5);
        const auto again = rate.update(140, 0.5);
        const auto frozen = rate.update(140, 0.5);
        check("watermark: the game's frame rate comes from its frame counter",
              !first && steady == 200 && !new_map && again == 240 && !frozen);
    }
    check("own aim: Hand Speed and Smoothing both change how it follows",
          follow_time(0.0f, 2.5f) < follow_time(0.0f, 1.0f) && follow_time(0.0f, 1.0f) < follow_time(0.0f, 0.4f) &&
              follow_time(1.0f, 1.0f) > 5.0f * follow_time(0.0f, 1.0f));
}

void check_config()
{
    {
        auto& combat = config::combat_settings;
        const auto kept = combat;
        check("config: the aimbot picks by crosshair at first", combat.global.aimbot_target_choice == 0);
        combat.global.aimbot_target_choice = 1;
        combat.overrides[0].aimbot_target_choice = 7;
        const auto saved = nlohmann::json::parse(config::build_config_json().dump());
        combat = kept;
        config::apply_config_json(saved);
        check("config: the aimbot's target choice is saved per group and clamped",
              combat.global.aimbot_target_choice == 1 && combat.overrides[0].aimbot_target_choice == 3);
        combat = kept;
    }
    auto& walk = config::general_settings.m_walk_bot;
    const auto before = walk;
    check("config: hiding and flashes start off",
          !walk.lost_enemy && !walk.react_to_flashes && !walk.avoid_fire && walk.target_choice == 0 &&
              !walk.soft_spray && !walk.relaxed_walk);
    walk.lost_enemy = walk.react_to_flashes = walk.avoid_fire = true;
    walk.soft_spray = walk.relaxed_walk = true;
    walk.aim_prefer_body = walk.aim_avoid_one_tap = true;
    walk.soft_spray_amount = 45;
    walk.soft_spray_burst = 12;
    walk.soft_spray_rest_ms = 310;
    walk.relaxed_walk_amount = 500;
    walk.relaxed_walk_fight_ms = 700;
    walk.relaxed_walk_stop_ms = 0;
    walk.target_choice = 2;
    walk.aim_prediction_max_ms = 85;
    walk.lost_ms = 2300;
    const auto text = config::build_config_json().dump();
    walk = before;
    config::apply_config_json(nlohmann::json::parse(text));
    check("config: Soft Spray survives save and load", walk.soft_spray && walk.soft_spray_amount == 45 &&
                                                           walk.soft_spray_burst == 12 && walk.soft_spray_rest_ms == 310);
    check("config: Prefer Body Aim and Avoid One Taps survive save and load, and only Legit turns them on",
          walk.aim_prefer_body && walk.aim_avoid_one_tap && !before.aim_prefer_body && !before.aim_avoid_one_tap &&
              config::with_preset(before, config::walk_preset::legit).aim_prefer_body &&
              config::with_preset(before, config::walk_preset::legit).aim_avoid_one_tap &&
              !config::with_preset(walk, config::walk_preset::rage).aim_prefer_body &&
              !config::with_preset(walk, config::walk_preset::rage).aim_avoid_one_tap);
    check("config: Relaxed Walking survives save and load",
          walk.relaxed_walk && walk.relaxed_walk_amount == 100 && walk.relaxed_walk_fight_ms == 700 &&
              walk.relaxed_walk_stop_ms == 0);
    check("config: a preset leaves the two alone",
          [&]
          {
              const auto rage = config::with_preset(walk, config::walk_preset::rage);
              return rage.soft_spray && rage.relaxed_walk &&
                     config::current_preset(rage) == config::walk_preset::rage;
          }());
    check("config: they survive save and load", walk.lost_enemy && walk.react_to_flashes && walk.avoid_fire &&
                                                    walk.target_choice == 2 &&
                                                    walk.aim_prediction_max_ms == 85 && walk.lost_ms == 2300);
    const auto with = [&](const std::string& from, const std::string& to)
    {
        auto changed = text;
        const auto at = changed.find(from);
        if (at == std::string::npos)
            return false;
        config::apply_config_json(nlohmann::json::parse(changed.replace(at, from.size(), to)));
        return true;
    };
    check("config: bad values are clamped", with("\"lost_ms\":2300", "\"lost_ms\":99999") && walk.lost_ms == 5000);
    check("config: an unknown target choice is clamped",
          with("\"target_choice\":2", "\"target_choice\":9") && walk.target_choice == 3);
    walk = before;
    check("config: a config without the keys keeps the defaults",
          with("\"lost_enemy\":true,", "") && !walk.lost_enemy);
    bool presets = true;
    for (int i = 1; i < 4; ++i)
    {
        walk = config::with_preset(before, static_cast<config::walk_preset>(i));
        const auto saved = nlohmann::json::parse(config::build_config_json().dump());
        walk = before;
        config::apply_config_json(saved);
        presets = presets && static_cast<int>(config::current_preset(walk)) == i && walk.autofire_spray;
    }
    check("config: walk bot presets survive save and load, all with spray", presets);
    walk = before;
}
} // namespace

int main()
{
    check_unsaved_changes();
    check_automations();
    check_texts();
    check_guns();
    check_prediction();
    check_flash();
    check_targets_and_fire();
    check_smooth();
    check_own_aim();
    check_logs();
    check_config();
    std::printf("%d failed\n", g_failed);
    std::fflush(stdout);
    // The product's globals expect the app's own shutdown order; this program never started it.
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(g_failed));
}
