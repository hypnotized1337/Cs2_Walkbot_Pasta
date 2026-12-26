#include <stdafx.hpp>
#include <platform/windows/storage.hpp>
#include <platform/windows/open_folder.hpp>
#include <config/settings.hpp>
#include <config/walk_presets.hpp>
#include <render/text/localization.hpp>
#include <ui/menu/menu.hpp>
#include <imgui.h>
#include <ui/menu/internal.hpp>
#include <ui/menu/page_tips.hpp>
#include <ui/menu/combat_widgets.hpp>
#include <format>

namespace ui
{
using namespace ui::menu::detail;

namespace
{
// Every tooltip the Walk Bot page shows, in one table. `panel` is the settings popup a row sits in ("" for a card
// row); it is needed because a label alone is ambiguous — "Distance" is a knife reach in one popup and could
// be anything in the next. Keep this table and docs/ui_remake/walkbot_tooltips.md in step: they are the same list.
constexpr ui::menu::tips::row_tip k_walk_tips[]{
    {"", "Enable Walk Bot",
     "Turns the bot on. Off, it sends no input and the automation card below is disabled; its saved switches come back "
     "when this is turned on again."},
    {"", "Preset",
     "How the bot fights. Legit is calm, Medium is balanced, Rage is as fast as it gets. Changing one of those settings "
     "yourself shows Custom."},
    {"", "Relaxed Walking",
     "Walks without hurry: slower looks around, steadier steps and a short pause now and then."},
    {"Relaxed Walking", "Smoothness",
     "How slowly it looks around on the way, and how long it stays on a corner."},
    {"Relaxed Walking", "Pause After Fights (ms)",
     "About how long it stands once a fight is over. 0 walks on at once."},
    {"Relaxed Walking", "Pause At Stops (ms)",
     "About how long it stands and looks around where a route ends. 0 walks on at once. Not while hunting an enemy."},
    {"", "Routes", "Where the route comes from: random nav-mesh points, or the routes you recorded on this map and side."},
    {"", "Behaviour",
     "How it moves and what it does on the way: hunting a seen enemy, turning the view, and breaking what is in the way."},
    {"Behaviour", "Hunt Enemies", "Heads for a known enemy instead of the route, and back to the route source once there is none."},
    {"Behaviour", "Turn Camera",
     "Turns the view along the route. Aim, the trigger, the menu and your own mouse always win over this."},
    {"Behaviour", "Break Obstacles",
     "Attacks vents, boards and glass that block the way. Doors are opened whether this is on or off."},

    {"Behaviour", "Avoid Fire",
     "Walks round burning floor, or waits until it is out when there is no way round. Caught in a fire, it steps out of "
     "it, also during a fight."},

    {"", "Own Aim",
     "The bot's own hand: a quick smooth turn onto the chosen hitboxes, then tracking. Its trigger is Autofire below. "
     "The Aimbot tab pauses while the bot plays with this on."},
    {"", "Fight First",
     "Which enemy in sight it fights first: the one nearest the crosshair, with the least health, looking at you, or "
     "closest to you. It stays on the enemy it is fighting unless another is clearly a better choice."},
    {"Own Aim", "Hand Speed", "How fast it turns to an enemy and follows it: 1 is a quick player, 2 a very fast one."},
    {"Own Aim", "Smoothing", "How soft the view moves in a fight: 0 is mechanical, 100 is calm but trails fast enemies."},
    {"Own Aim", "Jitter", "Micro movement added to the hand while it tracks, in degrees."},
    {"Own Aim", "Reaction Time (ms)", "How long a newly seen enemy has to stay in sight before the fight starts."},
    {"Own Aim", "Body If Lethal", "Takes a chest shot instead of the head when the chest shot would already kill."},
    {"Own Aim", "Prefer Body Aim",
     "The body before the head. The head is taken only when nothing else of the enemy is in sight."},
    {"Own Aim", "Avoid One Taps",
     "Leaves the head alone until the enemy is down to half its health. An enemy that shows only its head is not fought "
     "until then."},
    {"Own Aim", "Hitboxes", "What it may aim at and shoot. The highest one in sight is taken, unless Prefer Body Aim is on."},
    {"Own Aim", "Multi-Point",
     "Aims at several points per hitbox — the centre plus capsule ends and lateral points — instead of one centre."},
    {"Multi-Point", "Performance",
     "How many candidate points the geometry offers. High Performance is the cheapest per tick, Low the slowest."},
    {"Multi-Point", "Cap Points", "Adds the ends of the hitbox capsule as aim points."},
    {"Multi-Point", "Side Points", "Adds points to the sides of the hitbox capsule."},
    {"Multi-Point", "Display Multipoints", "Draws the computed points on the target."},
    {"Multi-Point", "Head Scale", "How far out from the head centre its points spread."},
    {"Multi-Point", "Body Scale", "How far out from the chest centre its points spread."},
    {"Multi-Point", "Limbs Scale", "How far out from the limb centres their points spread."},

    {"Spray Mode", "Soft Spray",
     "Softer recoil control, a slightly later release of the trigger and a rest between bursts."},
    {"Soft Spray", "Smoothness",
     "How soft the recoil control is and how late the trigger is released. Higher spreads the bullets more."},
    {"Soft Spray", "Burst Length",
     "About how many shots it fires before it rests. 0 keeps firing until the enemy is gone."},
    {"Soft Spray", "Rest Between Bursts (ms)",
     "About how long the trigger rests before the next burst."},

    {"", "Target Prediction",
     "Aims Own Aim at where a moving enemy will be when the view gets there, and moves the hand along with it."},
    {"Target Prediction", "Max Lead (ms)", "The furthest ahead it may aim. It uses only the time the hand still needs to get there. Lower is safer against sudden stops."},
    {"Target Prediction", "Show Prediction",
     "Draws where every enemy will be, Max Lead ahead, and how far the guess misses. Always on, also with the Walk Bot off."},
    {"Show Prediction", "Style", "The predicted body as a skeleton or as a box around it."},
    {"Show Prediction", "Color", "Color of the predicted body and its label."},

    {"", "Autofire (Triggerbot Settings)", "Fires when the bot's own aim is on a target, using the Triggerbot tab's settings."},
    {"", "Spray Mode", "Holds the trigger on SMGs, rifles and machine guns instead of one press per shot."},
    {"Spray Mode", "Settle Before First Shot (ms)",
     "The lock has to stay inside the start error for this long, so the first bullet leaves on a settled crosshair."},
    {"Spray Mode", "Start Error", "Aim error in degrees the lock must come inside before the spray may start."},
    {"Spray Mode", "Keep Error", "Aim error the lock may drift to while spraying; past it the spray releases."},
    {"Spray Mode", "Spray Log (CSV)", "Writes one CSV row per spray tick to Documents\\PASTA\\logs and keeps the newest 50 files. A "
     "debug aid."},

    {"", "React To Hits",
     "When a hit lands from an enemy out of view, turns quickly toward the likely shooter — the nearest enemy that can "
     "see you — and fights once it is in view."},

    {"", "Remember Hidden Enemies",
     "Stands and aims at the spot where the enemy it was fighting went out of sight. Off, it walks on."},
    {"Remember Hidden Enemies", "Remember For (ms)",
     "How long it watches the spot."},
    {"", "React To Flashes",
     "Fully blinded, it stops aiming and shooting and steps back until it can see again."},

    {"", "Show Route", "Draws the route the bot is walking."},
    {"Show Route", "Route Color", "The route line's colour."},
    {"Show Route", "Route Thickness", "The route line's width in pixels."},
    {"", "Show Nav Mesh", "Draws the nav mesh around you."},
    {"Show Nav Mesh", "Mesh Color", "The nav mesh line colour."},
    {"Show Nav Mesh", "Mesh Distance", "How far from you the nav mesh is drawn, in game units."},
    {"", "Recorded Routes", "Draws the routes recorded on this map and side. Recording itself is the Record Route Key."},
    {"Recorded Routes", "Record Route Key",
     "Press it to start recording a route, walk it yourself, press it again to stop. Kept per map and side."},
    {"Recorded Routes", "Folder", "Opens the folder the recorded routes are stored in."},

    {"", "Auto Crouch",
     "Crouches while the bot, the aimbot or the triggerbot is on a living enemy; stands up when that enemy dies "
     "or is out of sight."},
    {"", "Auto Scope",
     "Scopes sniper rifles while the bot's own aim fights. Stays scoped when the next enemy is already in sight, "
     "else leaves the scope after the kill."},
    {"", "Auto Bonus Weapon",
     "Taps the pickup key on a timer to grab bonus weapons. Only in deathmatch, and never in a fight. The "
     "bonus weapon stays in hand until it is empty."},
    {"Auto Bonus Weapon", "Pickup Key", "The game bind that picks a weapon up."},
    {"Auto Bonus Weapon", "Interval", "How often the pickup key is tapped, in milliseconds."},
    {"", "Auto Knife",
     "Finishes an enemy inside knife range with slot 3 and a secondary attack instead of the gun. Keeps the gun "
     "while another moving enemy is in sight."},
    {"Auto Knife", "Distance", "The range in game units that counts as knife range."},
    {"Auto Knife", "Respawn Grace (ms)",
     "A respawned enemy cannot be knifed until this much time has passed since its spawn."},
    {"Auto Knife", "Knife Only When Target Is AFK",
     "Only knives an enemy that is standing still, so the bot does not chase an active player."},
    {"Auto Knife", "Show Eligibility Debug", "Draws each enemy's knife anchor, spawn, moved flag and eligibility."},
    {"", "Auto Health Shot",
     "Below the health threshold, after a pause in damage and with no enemy close, uses the health shot and draws "
     "a gun again. Goes back to the gun if an enemy turns up first."},
    {"Auto Health Shot", "Health Below", "Uses the health shot below this health."},
    {"Auto Health Shot", "No Damage For", "Waits this long after the last damage before using the health shot."},
    {"Auto Health Shot", "No Enemy Within", "Never starts a use while a living enemy is this close. 0 turns the check off."},
    {"Auto Health Shot", "Use Bind", "The game bind that draws the health shot (X by default)."},
    {"Auto Health Shot", "Show Debug", "Draws the Auto Health Shot state on screen."},
    {"", "Auto Weapon Switch",
     "Swaps to a loaded weapon when the one in hand is empty, then swaps back after the switch-back time — held back "
     "while a fight is on."},
    {"Auto Weapon Switch", "Switch Delay", "Waits this long after the weapon runs dry before switching."},
    {"Auto Weapon Switch", "Switch Back", "Goes back to the primary this long after the switch, once no enemy is in sight. 0 never goes back."},
    {"Auto Weapon Switch", "Primary Slot", "The key that selects the primary firearm, sent to the game."},
    {"Auto Weapon Switch", "Pistol Slot", "The key that selects the pistol, sent to the game."},
    {"Auto Weapon Switch", "Debug Log", "Writes the Auto Weapon Switch decisions to the log."},
    {"", "Auto Reload",
     "Reloads under half a magazine, but only when no enemy can get a line of fire during the reload. An empty "
     "gun is reloaded at once."},

    {"", "Auto Buy", "Buy-menu codes bought on spawn: each item has a code, a side and a money condition."},
    {"Auto Buy", "Preset", "The preset being edited: the default one, or one per game mode."},
    {"Auto Buy", "Own Preset", "Uses this mode's preset instead of the default one."},
    {"Auto Buy", "One Random Item", "Buys one of the items that apply, at random, instead of all of them."},
    {"Auto Buy", "Enabled", "This item is bought."},
    {"Auto Buy", "Buy Code", "The digits pressed in the buy menu for this item."},
    {"Auto Buy", "Side", "Which side buys this item."},
    {"Auto Buy", "Money", "When the item is bought: always, below the amount, or at least the amount."},
    {"Auto Buy", "Amount", "The money the money rule compares against."},
    {"Auto Buy", "Remove Item", "Removes this item from the preset."},
    {"Auto Buy", "Add Item", "Adds an empty item to the preset, up to ten."},
};

using ui::menu::tips::k_automation_locked_tip;

[[nodiscard]] const char* walk_tip_text_for(std::span<const std::string_view> panels, const char* label)
{
    return ui::menu::tips::find(k_walk_tips, panels, label);
}
} // namespace

std::span<const ui::menu::tips::row_tip> menu::tips::walk_bot_tips()
{
    return k_walk_tips;
}

void menu_t::draw_walk_bot()
{
    auto& p = config::general_settings;
    auto& walk = p.m_walk_bot;
    using walk_settings = config::general_profile::walk_bot;

    // The buy preset editor moved here with Auto Buy. Keep its existing clamps and stored layout so old configs load
    // unchanged.
    walk.health_shot_health = std::clamp(walk.health_shot_health, 1, 99);
    walk.health_shot_damage_ms = std::clamp(walk.health_shot_damage_ms, 0, 15000);
    walk.health_shot_near_distance = std::clamp(walk.health_shot_near_distance, 0, 2000);
    walk.buy_edit = std::clamp(walk.buy_edit, 0, static_cast<int>(walk_settings::buy_mode_count) - 1);
    auto& preset = walk.buy_presets[static_cast<std::size_t>(walk.buy_edit)];
    preset.count = std::clamp(preset.count, 0, walk_settings::k_buy_items);
    const bool preset_editable = walk.buy_edit == walk_settings::buy_default || preset.custom;
    const int buy_rows = 1 + (walk.buy_edit != walk_settings::buy_default ? 1 : 0) +
                         (preset_editable ? 1 + preset.count + (preset.count < walk_settings::k_buy_items ? 1 : 0) : 0);

    ImGui::SetCursorPos({14.0f, 12.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::BeginChild("##walk_bot_cards", {772.0f, 568.0f}, false);
    begin_cards("##walk_bot_grid");

    // The page's rows get a long-hover tooltip each; the table above holds their text.
    const row_tip_scope row_tips{walk_tip_text_for};

    card_in_column("walk_bot", "WALK BOT", 5, 0,
                   [&]
                   {
                       toggle_row("Enable Walk Bot", walk.enabled);
                       static constexpr const char* presets[]{"Custom", "Legit", "Medium", "Rage"};
                       const auto shown = static_cast<int>(config::current_preset(walk));
                       auto picked = shown;
                       select_row("Preset", picked, presets);
                       if (picked != shown)
                           walk = config::with_preset(walk, static_cast<config::walk_preset>(std::clamp(picked, 0, 3)));
                       static constexpr const char* sources[]{"Random Points", "Recorded Routes"};
                       select_row("Routes", walk.mode, sources);
                       walk.mode = std::clamp(walk.mode, 0, config::general_profile::walk_bot::mode_count - 1);
                       toggle_popup_row("Relaxed Walking", walk.relaxed_walk, 3,
                                        [&]
                                        {
                                            slider_row("Smoothness", walk.relaxed_walk_amount, 0, 100, "%");
                                            slider_row("Pause After Fights (ms)", walk.relaxed_walk_fight_ms, 0, 2000);
                                            slider_row("Pause At Stops (ms)", walk.relaxed_walk_stop_ms, 0, 3000);
                                        });
                       settings_popup_row("Behaviour", 4,
                                          [&]
                                          {
                                              toggle_row("Hunt Enemies", walk.hunt);
                                              toggle_row("Turn Camera", walk.look);
                                              toggle_row("Break Obstacles", walk.breakables);
                                              toggle_row("Avoid Fire", walk.avoid_fire);
                                          });
                   });
    // Spray lives with the walk bot's other combat switches: one toggle here, no burst tuning to configure.
    const auto combat_rows = 8;
    card_in_column("walk_combat", "COMBAT", combat_rows, 0,
                   [&]
                   {
                       toggle_popup_row("Own Aim", walk.aim, 9,
                                        [&]
                                        {
                                            slider_row("Hand Speed", walk.aim_speed, 0.4f, 2.5f, "x", 0.1f);
                                            slider_row("Smoothing", walk.aim_smoothing, 0, 100, "%");
                                            slider_row("Jitter", walk.aim_jitter, 0.0f, 1.5f, "°", 0.05f);
                                            slider_row("Reaction Time (ms)", walk.aim_reaction_ms, 0, 500);
                                            using part = config::combat_profile::aim_part;
                                            toggle_row("Body If Lethal", walk.aim_body_lethal);
                                            {
                                                const locked_rows_scope rows{(walk.aim_hitboxes & part::body) == 0,
                                                                             walk_tip_text_for,
                                                                             "Needs Body in Hitboxes below."};
                                                toggle_row("Prefer Body Aim", walk.aim_prefer_body);
                                            }
                                            {
                                                const locked_rows_scope rows{(walk.aim_hitboxes & ~part::head) == 0,
                                                                             walk_tip_text_for,
                                                                             "Needs more than Head in Hitboxes below."};
                                                toggle_row("Avoid One Taps", walk.aim_avoid_one_tap);
                                            }
                                            aim_parts_row(walk.aim_hitboxes);
                                            ui::menu::combat::multipoint_row(walk.aim_multipoint,
                                                                             walk.aim_multipoint_config);
                                        });
                       {
                           const locked_rows_scope rows{!walk.aim, walk_tip_text_for,
                                                        "Needs Own Aim. Turn it on above to use this."};
                           ui::menu::combat::fight_first_row(walk.target_choice);
                       }
                       toggle_popup_row("Target Prediction", walk.aim_prediction, 2,
                                        [&]
                                        {
                                            slider_row("Max Lead (ms)", walk.aim_prediction_max_ms, 10, 100);
                                            // Works with the row above and the whole Walk Bot off, too.
                                            toggle_popup_row(
                                                "Show Prediction", walk.aim_prediction_show, 2,
                                                [&]
                                                {
                                                    static constexpr const char* styles[]{"Skeleton", "Box"};
                                                    select_row("Style", walk.aim_prediction_style, styles);
                                                    color_row("Color", walk.aim_prediction_color);
                                                });
                                        });
                       toggle_row("Autofire (Triggerbot Settings)", walk.autofire);
                       // The spray is the autofire held down: with Autofire off the mode has no owner for the
                       // trigger, so its settings stay visible but the row cannot be switched on out of context.
                       {
                           const widget_alpha_scope spray_alpha(walk.autofire ? 1.0f : 0.55f);
                           if (!walk.autofire)
                               ImGui::BeginDisabled();
                           toggle_popup_row(
                               "Spray Mode", walk.autofire_spray, 5,
                               [&]
                               {
                                   slider_row("Settle Before First Shot (ms)", walk.spray_settle_ms, 0, 500);
                                   slider_row("Start Error", walk.spray_start_error, 0.5f, 6.0f, "°", 0.1f);
                                   slider_row("Keep Error", walk.spray_keep_error, 0.5f, 6.0f, "°", 0.1f);
                                   // Keep under start would release every spray on the tick after its own gate.
                                   if (walk.spray_keep_error < walk.spray_start_error)
                                       walk.spray_keep_error = walk.spray_start_error;
                                   toggle_popup_row("Soft Spray", walk.soft_spray, 3,
                                                    [&]
                                                    {
                                                        slider_row("Smoothness", walk.soft_spray_amount, 0, 100, "%");
                                                        slider_row("Burst Length", walk.soft_spray_burst, 0, 30);
                                                        slider_row("Rest Between Bursts (ms)", walk.soft_spray_rest_ms, 0,
                                                                   1000);
                                                    });
                                   toggle_row("Spray Log (CSV)", walk.spray_log);
                               });
                           if (!walk.autofire)
                               ImGui::EndDisabled();
                       }
                       toggle_popup_row("Remember Hidden Enemies", walk.lost_enemy, 1,
                                        [&]
                                        {
                                            slider_row("Remember For (ms)", walk.lost_ms, 500, 5000);
                                        });
                       toggle_row("React To Hits", walk.react_to_hits);
                       toggle_row("React To Flashes", walk.react_to_flashes);
                   });
    // Recording: press the key, walk the route yourself (jumps and crouches are kept), press it again. Routes are
    // kept per map and side and played by "Recorded Routes".
    card_in_column(
        "walk_display", "ROUTE DISPLAY", 3, 1,
        [&]
        {
            toggle_popup_row("Show Route", walk.show_path, 2,
                             [&]
                             {
                                 color_row("Route Color", walk.path_color);
                                 slider_row("Route Thickness", walk.path_thickness, 0.5f, 6.0f, "px", 0.5f);
                             });
            toggle_popup_row("Show Nav Mesh", walk.show_mesh, 2,
                             [&]
                             {
                                 color_row("Mesh Color", walk.mesh_color);
                                 slider_row("Mesh Distance", walk.mesh_distance, 200.0f, 4000.0f, "u", 50.0f);
                             });
            // Recording: press the key, walk the route yourself (jumps and crouches are kept), press it
            // again. Routes are kept per map and side and played by "Recorded Routes"; the switch draws them.
            toggle_popup_row("Recorded Routes", walk.show_recordings, 2,
                             [&]
                             {
                                 keybind_row("Record Route Key", walk.record_key, true);
                                 if (button_row("Folder", "Open", row_action_icon::folder))
                                     (void)platform::windows::open_folder(
                                         platform::windows::runtime_storage::paths().root / L"walkbot");
                             });
        });

    // These controls used to live on Automations. They stay available only while the Walk Bot itself is enabled; the
    // stored values are left untouched, so turning the Walk Bot back on restores the previous switches.
    card_in_column(
        "walk_automation", "WALK BOT AUTOMATION", 8, 1,
        [&]
        {
            const auto automation_locked = !walk.enabled;
            // The locked card has one sentence for every row, and shows it without the long hover: a disabled control
            // is the only place that sentence can come from, so it must not wait.
            const row_tip_scope locked_rows{walk_tip_text_for, automation_locked ? k_automation_locked_tip : nullptr};
            if (automation_locked)
            {
                ImGui::BeginDisabled();
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.55f);
            }
            {
                const widget_alpha_scope alpha(automation_locked ? 0.55f : 1.0f);
                toggle_row("Auto Crouch", p.auto_crouch);
                toggle_row("Auto Scope", walk.auto_scope);
                toggle_popup_row("Auto Bonus Weapon", p.m_auto_bonus.enabled, 2,
                                 [&]
                                 {
                                     keybind_row("Pickup Key", p.m_auto_bonus.key, true, false);
                                     slider_row("Interval", p.m_auto_bonus.interval_ms, 250, 5000, " ms");
                                 });
                toggle_popup_row("Auto Knife", walk.auto_knife, 4,
                                 [&]
                                 {
                                     slider_row("Distance", walk.auto_knife_distance, 80.0f, 600.0f, " u", 10.0f);
                                     slider_row("Respawn Grace (ms)", walk.auto_knife_respawn_grace_ms, 0, 5000);
                                     toggle_row("Knife Only When Target Is AFK", walk.auto_knife_afk_only);
                                     toggle_row("Show Eligibility Debug", walk.auto_knife_debug);
                                 });
                toggle_popup_row("Auto Health Shot", walk.auto_health_shot, 5,
                                 [&]
                                 {
                                     slider_row("Health Below", walk.health_shot_health, 1, 99);
                                     slider_row("No Damage For", walk.health_shot_damage_ms, 0, 15000, " ms");
                                     slider_row("No Enemy Within", walk.health_shot_near_distance, 0, 2000, " u");
                                     keybind_row("Use Bind", walk.health_shot_key, true);
                                     toggle_row("Show Debug", walk.health_shot_debug);
                                 });
                toggle_popup_row("Auto Weapon Switch", walk.auto_weapon_switch.enabled, 6,
                                 [&]
                                 {
                                     slider_row("Switch Delay", walk.auto_weapon_switch.switch_delay_ms, 0, 250,
                                                " ms");
                                     slider_row("Switch Back", walk.auto_weapon_switch.switch_back_ms, 0, 3000,
                                                " ms");
                                     keybind_row("Primary Slot", walk.auto_weapon_switch.primary_slot, true);
                                     keybind_row("Pistol Slot", walk.auto_weapon_switch.pistol_slot, true);
                                     toggle_row("Debug Log", walk.auto_weapon_switch.debug_log);
                                     const auto slot_key = [](const int key)
                                     { return key > 6 && key < 256; };
                                     if (!slot_key(walk.auto_weapon_switch.primary_slot) ||
                                         !slot_key(walk.auto_weapon_switch.pistol_slot) ||
                                         walk.auto_weapon_switch.primary_slot == walk.auto_weapon_switch.pistol_slot)
                                         ImGui::TextColored(ImVec4{1.0f, 0.45f, 0.45f, 1.0f}, "%s",
                                                            render::localization::tr(
                                                                "Bind both slots to keyboard keys"));
                                 });
                toggle_row("Auto Reload", walk.auto_reload);
                toggle_popup_row(
                    "Auto Buy", walk.auto_buy, buy_rows,
                    [&]
                    {
                        static constexpr const char* presets[]{"Default", "Premier", "Competitive",
                                                               "Wingman", "Casual",  "Deathmatch"};
                        select_row("Preset", walk.buy_edit, presets);
                        if (walk.buy_edit != walk_settings::buy_default)
                            toggle_row("Own Preset", preset.custom);
                        if (!preset_editable)
                            return;
                        toggle_row("One Random Item", preset.random_one);
                        int remove = -1;
                        for (int i = 0; i < preset.count; ++i)
                        {
                            auto& item = preset.items[static_cast<std::size_t>(i)];
                            static constexpr const char* side_names[]{"", " T", " CT"};
                            const auto label =
                                std::format("{} {}{}{}", render::localization::tr("Item"),
                                            item.code[0] ? item.code.data() : "?",
                                            side_names[std::clamp(item.side, 0, 2)],
                                            item.money_rule == 1   ? std::format(" < ${}", item.money)
                                            : item.money_rule == 2 ? std::format(" >= ${}", item.money)
                                                                   : std::string{});
                            const auto row = std::format("{}###buy_item_{}", label, i);
                            settings_popup_row(
                                row.c_str(), 6,
                                [&]
                                {
                                    toggle_row("Enabled", item.enabled);
                                    text_input_row("Buy Code", item.code.data(), item.code.size());
                                    static constexpr const char* sides[]{"Both Sides", "T", "CT"};
                                    select_row("Side", item.side, sides);
                                    static constexpr const char* rules[]{"Any Money", "Less Than", "At Least"};
                                    select_row("Money", item.money_rule, rules);
                                    slider_row("Amount", item.money, 0, 16000, "$");
                                    if (button_row("Remove Item", "Remove", row_action_icon::none))
                                        remove = i;
                                });
                        }
                        if (remove >= 0)
                        {
                            for (int i = remove; i + 1 < preset.count; ++i)
                                preset.items[static_cast<std::size_t>(i)] =
                                    preset.items[static_cast<std::size_t>(i + 1)];
                            preset.items[static_cast<std::size_t>(--preset.count)] = {};
                        }
                        if (preset.count < walk_settings::k_buy_items &&
                            button_row("Add Item", "Add", row_action_icon::none))
                        {
                            preset.items[static_cast<std::size_t>(preset.count)] = {true, {}, 0, 0, 2000};
                            ++preset.count;
                        }
                    });
            }
            if (automation_locked)
            {
                ImGui::PopStyleVar();
                ImGui::EndDisabled();
            }
        });

    end_cards();
    ImGui::EndChild();
    ImGui::PopStyleVar();
}
} // namespace ui
