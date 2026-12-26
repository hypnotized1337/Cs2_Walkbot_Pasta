#pragma once

#include <windows.h>

#include <cstdint>
#include <array>

#include <foundation/color.hpp>
#include <config/combat.hpp>
#include <config/game_controls.hpp>

namespace config
{

struct general_profile
{
    enum class screen_anchor : std::uint8_t
    {
        top_left,
        top_right,
        bottom_left,
        bottom_right
    };

    struct screen_layout
    {
        constexpr screen_layout(const float x = 40.0f, const float y = 40.0f)
            : offset_x(x)
            , offset_y(y)
            , legacy_position_x(x)
            , legacy_position_y(y)
        {
        }

        screen_anchor anchor{screen_anchor::top_left};
        float offset_x{40.0f};
        float offset_y{40.0f};
        float scale{1.0f};
        int version{1};

        // Read only while migrating configs that stored absolute position_x/y.
        float legacy_position_x{40.0f};
        float legacy_position_y{40.0f};
    };

    struct bullet_tracers
    {
        bool enabled{false};
        foundation::rgba color{192, 203, 229, 200};
        float duration{2.0f};
        float thickness{1.5f};
        bool bloom{true};
        int max_count{40};
        bool draw_cubes{true};
        bool draw_line{true};
        float cube_half{1.25f};
        foundation::rgba cube_edge_color{192, 203, 229, 230};
        float cube_face_alpha{38.0f};
        float fade_near{45.0f};
        float fade_far{160.0f};
    } m_bullet_tracers{};

    struct hitmarker
    {
        bool enabled{true};
        foundation::rgba color{245, 247, 250, 255};
        float size{8.0f};
        float gap{3.0f};
        float thickness{1.5f};
        float duration{0.55f};
    } m_hitmarker{};

    struct hitsound
    {
        bool enabled{true};
        int style{4}; // 0 soft, 1 glass, 2 pluck, 3 crisp, 4 flesh
        float volume{0.55f};
        bool show_damage{true};
        foundation::rgba damage_color{255, 108, 112, 255};
        float damage_size{13.0f};
        float damage_duration{0.75f};
        float damage_rise{30.0f};
    } m_hitsound{};

    // Trajectory preview: draws the predicted path of the held grenade and of live projectiles. The version gate
    // invalidates profiles from before the preview was removed, which were left enabled.
    struct grenades
    {
        static constexpr int k_config_version{1};

        bool enabled{false};
        int config_version{k_config_version};
        bool local_only{false};
        foundation::rgba color{255, 255, 255, 200};
        float thickness{2.0f};
        bool bloom{true};
        foundation::rgba bloom_color{120, 170, 255, 58};
        float bloom_radius{3.0f};
        bool show_bounces{true};
        foundation::rgba bounce_color{120, 170, 255, 235};
        float bounce_size{4.0f};
        bool show_endpoint{true};
        foundation::rgba endpoint_color{255, 255, 255, 235};
        float endpoint_size{8.0f};
    } m_grenades{};

    // Lineup helper: draws map-specific grenade lineups and can aim and release the selected throw through the
    // game's own binds. The version gate invalidates old profiles from before the feature was removed, which were
    // left enabled with the primary mouse button as the activation key.
    struct nade_helper
    {
        static constexpr int k_config_version{1};

        bool enabled{false};
        int config_version{k_config_version};

        float draw_distance{800.0f};
        float stand_distance{220.0f};
        float stand_radius{22.0f};
        // Broad radius keeps the marker easy to acquire; automatic execution uses the tighter horizontal and
        // vertical tolerances below.
        float release_radius{6.0f};
        float height_tolerance{8.0f};

        bool show_action{true};
        bool show_distance{true};

        foundation::rgba plaque_background{12, 13, 18, 205};
        foundation::rgba plaque_text{245, 245, 250, 255};
        foundation::rgba plaque_accent{120, 170, 255, 255};
        foundation::rgba stand_marker{120, 170, 255, 235};
        foundation::rgba stand_marker_active{110, 235, 140, 245};
        foundation::rgba aim_marker{245, 245, 250, 235};

        bool aim_assist{true};
        bool auto_release{true};
        int aim_key{VK_XBUTTON2};
        int aim_smoothing{18};
        // Angular error (degrees) at which the aim counts as converged and the marker switches from "aim here" to
        // "throw now".
        float aim_threshold{0.35f};
        int lock_time_ms{45};
    } m_nade_helper{};

    struct watermark
    {
        bool enabled{true};
        screen_layout layout{40.0f, 40.0f};
        bool vertical{};
        bool show_ping{true};
        bool show_loss{true};
        bool show_cpu{true};
        bool show_fps{true};
        // The Windows name and picture. Off: it would be in every screenshot and stream.
        bool show_profile{};
    } m_watermark{};

    // Movable panel (like the watermark) listing the players currently
    // spectating the local player, with their observer mode.
    struct spectator_list
    {
        bool enabled{false};
        bool show_avatars{true};
        screen_layout layout{40.0f, 320.0f};
    } m_spectator_list{};

    struct event_log
    {
        bool enabled{false};
        int position{0}; // 0 top left, 1 top right
        float duration{5.0f};
        int max_entries{5};
        bool show_shots{true};
        bool show_hits{true};
        bool show_kills{true};
        bool show_misses{true};
        bool show_blocked{true};
        bool show_info{true};
    } m_event_log{};

    struct keybind_list
    {
        bool enabled{false};
        screen_layout layout{40.0f, 260.0f};
        bool show_always{true};
        bool show_hold{true};
        bool show_toggle{true};
    } m_keybind_list{};

    struct bomb_info
    {
        screen_layout layout{40.0f, 200.0f};
    } m_bomb_info{};

    // Walk bot (its own menu page): walks the player along routes over the map's navigation mesh by pressing the
    // movement keys and turning the view like a player, plus round and match automation around it.
    struct walk_bot
    {
        // Where the routes come from. Jumps and ladders are always used; the game keys (use, reload, buy menu) are the
        // game binds in Misc > General.
        enum mode_t : int
        {
            random_points = 0,
            recorded = 1,
            mode_count
        };
        bool enabled{false};
        int mode{random_points};
        bool hunt{false}; // heads for a known enemy instead, back to the route source when there is none
        bool look{true};  // turns the view along the way, yielding to aim, triggers, the menu and the player's mouse
        // Relaxed Walking: slower eyes and steadier keys on the way, and a pause now and then. Milliseconds are averages.
        bool relaxed_walk{false};
        int relaxed_walk_amount{60};    // percent
        int relaxed_walk_fight_ms{500}; // stands after a fight
        int relaxed_walk_stop_ms{600};  // stands and looks round where a route ends
        // Soft Spray: softer recoil control, a later release and short bursts with a rest between them.
        bool soft_spray{false};
        int soft_spray_amount{60}; // percent
        int soft_spray_burst{0};   // shots, 0 for no limit
        int soft_spray_rest_ms{200};
        bool avoid_fire{false};      // walks round burning floor, waits when there is no way round, steps out of it
        bool breakables{true};       // breaks vents, boards and glass on the way with attack (doors are always opened)
        int record_key{VK_F8};       // starts and stops recording a route
        bool show_recordings{false}; // draws the recorded routes of this map and side
        // Fighting: its own aim (a player's hand: a quick smooth turn onto the chosen hitboxes, then tracking), the
        // trigger bot as autofire (its settings from the Triggerbot tab), and turning towards hits from unseen enemies.
        bool aim{true};
        int target_choice{combat_profile::target_choice::crosshair}; // which enemy in sight is fought first
        float aim_speed{1.0f}; // the hand's speed: 1 is a quick player, 2 a very fast one
        int aim_hitboxes{combat_profile::aim_part::head}; // aim-part bitmask of the hitboxes it may aim at
        // Optional multipoint aim: the centre plus capsule ends and lateral points. Off keeps one centre per part.
        bool aim_multipoint{false};
        combat_profile::multipoint_settings aim_multipoint_config{};
        bool aim_body_lethal{true}; // takes a chest shot instead of the head when the chest shot would kill
        bool aim_prefer_body{false};   // the body before the head; the head only when no body point is in sight
        bool aim_avoid_one_tap{false}; // leaves the head alone until the enemy is down to half its health
        int aim_smoothing{20};      // extra ease on the fight hand: 0 mechanical, 100 calm
        float aim_jitter{0.08f};    // micro movement of the hand while it tracks, in degrees
        int aim_reaction_ms{100};   // how long a newly seen enemy must stay in sight before the fight starts
        // Aims at where a moving enemy will be when the view gets there instead of where it was sampled, and
        // moves the hand along with it. The lead is capped so a bad guess stays small.
        bool aim_prediction{false};
        int aim_prediction_max_ms{60};
        // Draws where the prediction puts the enemy being fought. Works with the prediction itself off, to judge it first.
        enum prediction_style : int
        {
            prediction_skeleton = 0,
            prediction_box = 1,
            prediction_style_count
        };
        bool aim_prediction_show{false};
        int aim_prediction_style{prediction_skeleton};
        foundation::rgba aim_prediction_color{255, 170, 60, 230};
        // Scopes sniper rifles (AWP, SSG 08, SCAR-20, G3SG1) while the own aim fights. One secondary-attack tap puts
        // the scope up; after a kill the knife slot (3) is selected, which leaves the scope, and the primary slot (1)
        // is drawn again for the next target.
        bool auto_scope{true};
        bool autofire{true};
        bool autofire_spray{false}; // holds the trigger on SMGs, rifles and machine guns instead of one press per shot
        bool spray_log{false};      // opt-in: writes one CSV row per spray tick to Documents\PASTA\logs
        // The spray presses only once the fight hand has held its error inside the start threshold for this long, so
        // the first bullet leaves on a settled crosshair instead of while the aim still crosses the target.
        int spray_settle_ms{60};
        float spray_start_error{1.5f}; // degrees of aim error the lock must come inside before the spray may start
        float spray_keep_error{3.0f};  // degrees the lock may drift to while spraying; past it the spray releases
        // Close-quarters knife: an enemy inside this range is finished with slot 3 and a secondary attack instead of
        // the gun. The AFK check keeps the bot from chasing an active player.
        bool auto_knife{false};
        float auto_knife_distance{300.0f};
        bool auto_knife_afk_only{true};
        int auto_knife_respawn_grace_ms{1500}; // a respawned enemy cannot be knifed before this grace has passed
        bool auto_knife_debug{false};          // draws each enemy's knife anchor, spawn, moved flag and eligibility
        bool react_to_hits{true};
        // An enemy that goes behind cover: stand and watch the spot it left. Off walks on with the route.
        bool lost_enemy{false};
        int lost_ms{1500};            // how long the spot stays interesting
        bool react_to_flashes{false}; // blinded: no aiming, no shooting, a few steps back
        bool show_path{true};
        foundation::rgba path_color{120, 170, 255, 220};
        float path_thickness{2.0f};
        bool show_mesh{true};
        foundation::rgba mesh_color{235, 240, 255, 46};
        float mesh_distance{1400.0f};

        bool auto_buy{false};
        // Buy presets: the default one and one per mode (used instead of the default when `custom`). Each item is a
        // buy-menu code (the digits pressed in the menu), a side and a money condition; fixed buffers keep the
        // settings trivially copyable (the overlay watches them byte by byte).
        struct buy_item
        {
            bool enabled{};
            std::array<char, 4> code{};
            int side{};       // 0 both, 1 T, 2 CT
            int money_rule{}; // 0 any amount, 1 less than `money`, 2 at least `money`
            int money{2000};
        };
        static constexpr int k_buy_items = 10;
        struct buy_preset
        {
            bool custom{};     // a mode preset is used only when set; otherwise the default applies
            bool random_one{}; // buy one of the items that apply, at random, instead of all of them
            int count{};       // items in use, the first `count` of `items`
            std::array<buy_item, k_buy_items> items{};
        };
        enum buy_mode : int
        {
            buy_default,
            buy_premier,
            buy_competitive,
            buy_wingman,
            buy_casual,
            buy_deathmatch,
            buy_mode_count
        };
        // Every preset starts empty: the user adds the items a mode needs ("Add Item").
        std::array<buy_preset, buy_mode_count> buy_presets{};
        int buy_edit{}; // the preset the menu shows
        // Auto Weapon Switch: when the firearm in hand runs dry, switch to the other firearm slot for a moment and
        // switch back afterwards. The slot keys are keyboard virtual keys sent directly to the game.
        struct auto_weapon_switch_settings
        {
            bool enabled{false};
            int switch_delay_ms{40};
            int switch_back_ms{800}; // 0 never switches back
            int primary_slot{'1'};
            int pistol_slot{'2'};
            bool debug_log{false};
        };
        auto_weapon_switch_settings auto_weapon_switch{};
        bool auto_reload{true};
        // Auto health shot: a standalone automation (it does not need the walk bot). Below `health_shot_health`, once
        // `health_shot_damage_ms` have passed since the last hit, while Auto Knife is idle and while the bot is not
        // aiming at or shooting anyone, the game bind that draws the health shot (use weapon_healthshot, X by default)
        // is pressed until the syringe is in hand, the primary attack is held for the injection, and a firearm is
        // drawn again. A use is not started while a living enemy is within `health_shot_near_distance` units.
        bool auto_health_shot{false};
        int health_shot_health{50}; // use the health shot below this health
        int health_shot_damage_ms{5000}; // wait this long after taking damage before using
        // Hold the use while a living enemy is this close. 0 disables the gate. Drawing and injecting keep the hands
        // and the weapon slot busy well past a second, which is the worst moment to have someone come round a corner.
        int health_shot_near_distance{400};
        int health_shot_key{'X'};   // the game bind that draws the health shot
        bool health_shot_debug{false}; // draws the Auto Health Shot state on screen

        bool auto_rejoin{false};
        int game_mode{0}; // match_logic::game_mode: deathmatch, casual, competitive, wingman, premier
        int team{0};      // 0 T, 1 CT
        bool auto_disconnect{false};
        int disconnect_score{450};
        int disconnect_minutes{4};
        int disconnect_spread{20}; // percent of random extra time
    } m_walk_bot{};

    game_controls m_game_controls{};

    struct auto_stop
    {
        bool enabled{false};
        bool physical_fire{true};
        bool predictive_trigger{true};
        float stop_speed{8.0f};
        float required_shoot_speed{34.0f};
    } m_auto_stop{};

    // Bunny Hop: while the activation key is held, taps the game's jump bind once per new simulation time while the
    // player is on the ground. Kept off by default; the embedded profile also sets it off.
    struct bunny_hop
    {
        bool enabled{false};
        int activation_key{VK_SPACE};
    } m_bunny_hop{};
    // Draws the triggerbot decision trace. Off by default so the trace costs nothing unless it is being diagnosed.
    bool trigger_debug_overlay{false};

    // Interface language: 0 English, 1 Russian (render::localization::id).
    static constexpr int k_language_count = 2;
    int language{0};
    float menu_scale{1.0f};
    float overlay_opacity{0.86f};

    bool auto_accept{true};
    // Hold the game's duck bind while the aimbot is engaged with a live target; the duck is lifted when that target
// dies or breaks the sight line.
    bool auto_crouch{false};
    struct auto_bonus
    {
        bool enabled{false};
        int key{'G'};
        int interval_ms{1000};
    } m_auto_bonus{};
    bool obs_bypass{false};
    bool limit_fps{true};
    int fps_limit{240};
    bool use_gpu{true};
    // ui::resource_priority levels: 0 game first, 1 balanced, 2 overlay first. The defaults are the long-standing
    // behaviour: the same CPU class as the game, GPU work below it.
    int cpu_priority{1};
    int gpu_priority{0};
};

} // namespace config
