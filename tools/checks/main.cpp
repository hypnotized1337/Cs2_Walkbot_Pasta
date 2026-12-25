// Checks that need no game and no window: the walk bot's pure decisions and the config's save and load.
//
//   build/bin/pasta_checks.exe        prints one line per check; the exit code is the number of failures
//
// It links the product's compiled objects. Settings live in memory only: no config file or registry value is touched.
#include <stdafx.hpp>
#include <config/settings.hpp>
#include <config/walk_presets.hpp>
#include <features/misc/walk_bot_logic.hpp>

#include <cstdio>

namespace
{
int g_failed = 0;

void check(const char* name, const bool ok)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name);
    g_failed += ok ? 0 : 1;
}

using namespace std::chrono_literals;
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

void check_config()
{
    auto& walk = config::general_settings.m_walk_bot;
    const auto before = walk;
    check("config: hiding and flashes start off",
          !walk.lost_enemy && !walk.react_to_flashes);
    walk.lost_enemy = walk.react_to_flashes = true;
    walk.aim_prediction_max_ms = 85;
    walk.lost_ms = 2300;
    const auto text = config::build_config_json().dump();
    walk = before;
    config::apply_config_json(nlohmann::json::parse(text));
    check("config: they survive save and load", walk.lost_enemy && walk.react_to_flashes &&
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
    check_guns();
    check_prediction();
    check_flash();
    check_config();
    std::printf("%d failed\n", g_failed);
    std::fflush(stdout);
    // The product's globals expect the app's own shutdown order; this program never started it.
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(g_failed));
}
