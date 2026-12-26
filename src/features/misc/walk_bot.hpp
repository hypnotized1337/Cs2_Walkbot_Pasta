#pragma once

#include <features/misc/input_lifecycle.hpp>
#include <features/misc/walk_bot_logic.hpp>

#include <unordered_set>
#include <diagnostics/rate_gate.hpp>
#include <foundation/math/vector.hpp>
#include <game/state/entities.hpp>
#include <render/draw.hpp>
#include <simulation/nav_mesh.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace features::misc
{
// Walks the local player along a route over the map's navigation mesh: to random points, at the nearest enemy, or along
// a route the player recorded. The route is pulled tight and rounded into a smooth line and followed by looking ahead
// along it. It presses the movement, jump, duck, use and attack keys against the current view, and (when allowed) turns
// the view the way a player looks where they walk. The view is shared: aim, triggers, game menus, the Vesta menu and
// the player's own mouse always win; the walker comes back after a human pause (at once after a kill).
class walk_bot_t
{
public:
    void tick();                                        // movement worker
    void on_render(render::draw::draw_list& draw_list); // render thread
    // Asks the movement worker to drop everything that belonged to the previous map/match (route, nav graph,
    // bans, buy queue, scope and view state). Safe from any thread.
    // Stepping out of a fire right now: Auto Stop must not hold the feet for a shot meanwhile.
    [[nodiscard]] bool leaving_fire() const noexcept;
    void request_reset() noexcept { m_reset_requested.store(true, std::memory_order_release); }

private:
    using owned_control = input_lifecycle::owned_control;
    using step = simulation::nav_graph::step;
    using move = simulation::nav_graph::move;
    using clock = std::chrono::steady_clock;

    enum class action : std::uint8_t
    {
        none,
        jump,
        crouch_jump,
        ladder_up,
        ladder_down,
    };

    // Auto scope follows the fight with weapon switches instead of scope taps: one RMB scopes in, 3 (knife) leaves the
    // scope after a kill, and 1 draws the sniper again for the next target.
    enum class scope_state : std::uint8_t
    {
        idle,
        scoping,   // RMB was pressed; waiting for m_bIsScoped
        scoped,    // the scope is up under the auto scope's care
        holstering, // 3 was pressed; waiting for the knife
        holstered,  // the knife is out after a kill
        drawing,    // 1 was pressed; waiting for the sniper to come out
    };

    // The smooth line the player follows, resampled at a fixed spacing. An action starts at its point; `goal` is where
    // it ends (landing, top or bottom of the ladder).
    struct path_point
    {
        foundation::vec3 position{};
        float distance{};
        action act{action::none};
        foundation::vec3 goal{};
        float goal_distance{};
        std::int32_t ladder{-1};
        std::uint32_t from{};
        std::uint32_t to{};
        bool duck{};
        bool in_action{};
    };
    using path = std::vector<path_point>;

    struct player_state
    {
        std::uintptr_t pawn{};
        std::uintptr_t controller{};
        foundation::vec3 origin{};
        foundation::vec3 velocity{};
        foundation::vec3 view{};      // pitch, yaw: the rendered CViewRender camera
        foundation::vec3 base_view{}; // pitch, yaw: v_angle, the base the game adds bullet punch to
        foundation::vec3 eye{};
        int team{};
        bool on_ground{};
        bool on_ladder{};
        bool in_buy_zone{};
        bool buy_menu_open{};
        bool immune{};          // respawn protection (deathmatch)
        bool moved{};           // has moved since the spawn (deathmatch closes the buy menu then)
        bool has_main_weapon{}; // carries an SMG, rifle, shotgun, sniper rifle or machine gun
        float spawn_time{};     // game time of the last spawn (changes on every spawn, also without a death)
        int money{};
    };

    // A door or a breakable lying across the route ahead.
    struct obstacle
    {
        enum class kind : std::uint8_t
        {
            none,
            door,
            breakable,
        };
        kind type{kind::none};
        std::uintptr_t entity{};
        foundation::vec3 center{};
        float distance{}; // along the route from the player
    };

    // How the view is steered this tick.
    struct gaze
    {
        enum class mode : std::uint8_t
        {
            route,       // look ahead along the way, a resting pitch
            fixed_pitch, // look towards `point` horizontally, at `pitch`
            aim,         // look straight at `point` (doors, breakables)
            check,       // look at `point` at a hand's pace: a corner or a doorway where an enemy could show up
            fight,       // the walk bot's own aim: onto `point` (the chosen enemy hitbox) quickly, then tracking it
        };
        mode how{mode::route};
        foundation::vec3 point{};
        float pitch{};
        float urgency{}; // check: 0 a far corner (slow, calm hand) .. 1 right at it (quick)
        int part{};      // fight: the config::combat_profile::aim_part bit of `point`
        foundation::vec3 velocity{}; // fight: how `point` moves against the eye, zero without prediction
        foundation::vec3 lead{};     // fight: how far `point` is ahead of the enemy
        int allowed{};               // fight: the aim_part bits that may be shot on this enemy
    };

    // ---- reading the game
    [[nodiscard]] bool read_player(player_state& out) const;
    // Fighting: what the view and the feet do about enemies this tick.
    struct combat_plan
    {
        enum class kind : std::uint8_t
        {
            none,
            engage, // an enemy in sight: stand, aim, let autofire shoot
            evade,  // a spawn-protected enemy close by: watch it and walk round it sideways
            react,  // hit by someone unseen: turn roughly towards where it came from, keep walking
            knife,  // close enemy: draw the knife, walk at it and secondary-attack
            hold,   // the enemy went behind cover: stand and watch the spot it left
            blind,  // flashed: no aim, no shot, a few steps back
        };
        kind what{kind::none};
        gaze view{};
        foundation::vec3 wish{}; // evade: the way to move
        std::uintptr_t enemy{};  // knife: the pawn being engaged
        foundation::vec3 target{}; // knife: its feet
        float distance{};          // knife: horizontal distance to it
    };
    [[nodiscard]] combat_plan combat(const player_state& player, clock::time_point now);
    // Blinded: backwards, away from `from`, towards cover when some is near.
    void step_back(const simulation::nav_graph& graph, const player_state& player, const foundation::vec3& from,
                   clock::time_point now);
    [[nodiscard]] bool step_is_safe(const simulation::nav_graph& graph, const player_state& player,
                                    const foundation::vec3& direction) const;
    // The sniper scope: one secondary-attack tap puts it up while the own aim fights; after the target dies the knife
    // key is pressed to leave the scope, and the primary slot is drawn again straight away for the next target.
    void servo_scope(clock::time_point now);
    [[nodiscard]] bool set_secondary_control(owned_control& control, bool pressed);
    [[nodiscard]] bool set_scope_control(bool pressed);
    void handle_knife(const player_state& player, const combat_plan& plan, clock::time_point now);
    // Draws the weapon the knife feature put away once the engagement is over.
    void restore_knife_weapon(const player_state* player, clock::time_point now);
    void draw_prediction(render::draw::draw_list& draw_list) const; // render thread
    // Show Prediction: predicts every enemy, with the walk bot on or off. Sends no input.
    void preview_predictions(clock::time_point now);
    // A fight needs a gun that can shoot: draws one when something else is in hand and reloads an empty one.
    void ready_weapon(const player_state& player, clock::time_point now);
    void press_reload(clock::time_point now);
    // The hitboxes the autofire may shoot at this tick.
    [[nodiscard]] int fire_parts(int aimed_part, int allowed_parts, bool prefer_body,
                                 clock::time_point now);
    // Instead of staring along the route: now and then a look at a spot an enemy could come from.
    [[nodiscard]] gaze check_corners(const simulation::nav_graph& graph, const player_state& player, const gaze& along,
                                     clock::time_point now);
    [[nodiscard]] bool game_ui_open(const player_state& player) const;
    [[nodiscard]] static bool same_level(const player_state& player, const foundation::vec3& point);

    // ---- planning (walk_bot_path.cpp)
    [[nodiscard]] std::shared_ptr<const path>
    build_path(const simulation::nav_graph& graph, const std::vector<step>& steps, const foundation::vec3& start) const;
    [[nodiscard]] bool plan_to(const simulation::nav_graph& graph, const player_state& player, std::uint32_t goal_area,
                               const foundation::vec3& goal_point, bool require_direct, bool keep_character = false);
    [[nodiscard]] bool plan_random(const simulation::nav_graph& graph, const player_state& player);
    [[nodiscard]] bool plan_hunt(const simulation::nav_graph& graph, const player_state& player, clock::time_point now);
    [[nodiscard]] bool plan_recording(const simulation::nav_graph& graph, const player_state& player);
    void install_path(std::shared_ptr<const path> route, const foundation::vec3& destination);
    void reset_route();
    // Everything that watches one route's progress. Movement worker only.
    void clear_route_watch();
    [[nodiscard]] float route_length(const std::vector<step>& steps, const foundation::vec3& start) const;

    // ---- fire (walk_bot_fire.cpp)
    void see_fire(bool wanted, const player_state& player);
    [[nodiscard]] std::vector<bool> burning_areas(const simulation::nav_graph& graph) const; // empty without fire
    // How far along the route the first burning stretch is.
    [[nodiscard]] std::optional<float> fire_ahead(const path& route) const;
    [[nodiscard]] bool wait_for_fire(const simulation::nav_graph& graph, std::shared_ptr<const path>& route,
                                     const player_state& player, bool recorded, clock::time_point now);
    [[nodiscard]] bool leave_fire(const player_state& player, clock::time_point now);

    // ---- moving (walk_bot_drive.cpp)
    [[nodiscard]] gaze drive(const simulation::nav_graph& graph, const path& route, const player_state& player,
                             clock::time_point now);
    [[nodiscard]] foundation::vec3 clear_steering(const path& route, const player_state& player, float progress,
                                                  float cap) const;
    void watch_progress(const simulation::nav_graph& graph, const path& route, const player_state& player,
                        clock::time_point now, bool pressing);
    void scan_obstacles(const path& route, const player_state& player, clock::time_point now);
    void press_towards(const foundation::vec3& direction, float view_yaw);
    [[nodiscard]] bool set_control(owned_control& control, bool pressed);
    void bind_controls();
    void gate_movement(bool enabled);
    // Lets go of the movement keys but keeps the player's own keys gated: a pause of the walk, not its end.
    void release_movement();
    void release_keys();
    // The walk was interrupted (a fight, a menu, the player) and goes on now: time spent away is not being stuck.
    void resume_after_pause(clock::time_point now);
    void stop_walking();
    void reset_state();
    void tap_key(std::uint16_t key);
    void vary_route();
    // Deathmatch right after a respawn, before the buy is done: the player must not move or the game takes the buy
    // menu away.
    [[nodiscard]] bool buy_holds_movement(const player_state& player) const;
    void release_tapped_key(bool now_anyway);
    void tap_attack(clock::time_point now);
    void release_attack(clock::time_point now);

    // ---- view (walk_bot_view.cpp)
    void look(const player_state& player, const gaze& target, bool blocked, clock::time_point now);

    // ---- extras (walk_bot_extras.cpp)
    void auto_buy(const player_state& player, clock::time_point now);
    void auto_reload(const player_state& player, const path* route, clock::time_point now);
    // Auto Weapon Switch: release handshake, candidate readiness, slot tap, verification, switch back and the
    // one-shot reload nudge.
    void service_auto_weapon_switch(const player_state& player, clock::time_point now);
    void release_auto_weapon_switch(bool reset_latches, bool hold_owner = false);
    void refresh_auto_switch_latches();
    void latch_auto_switch_dry(std::uintptr_t weapon, std::uint32_t type, int clip, const char* reason,
                               int candidate_clip = -1, bool candidate_reloading = false);
    void note_auto_switch(clock::time_point now, std::uintptr_t weapon);
    void reset_auto_switch_engagement(clock::time_point now);
    [[nodiscard]] bool auto_switch_engaged(clock::time_point now) const;
    void log_auto_switch(const char* reason, std::uintptr_t weapon, std::uint32_t type, int clip,
                         const std::string& candidate, const std::string& result, int candidate_clip = -1,
                         bool candidate_reloading = false);
    void record(const player_state& player);
    void finish_recording();
    void load_recordings(const std::string& map, int team);
    void note_idle(std::uint32_t reason);

    std::atomic<bool> m_reset_requested{};

    // Route state, shared with the render thread.
    mutable std::mutex m_route_mutex{};
    std::shared_ptr<const simulation::nav_graph> m_graph{};
    std::shared_ptr<const path> m_path{};
    std::atomic<float> m_progress{};
    foundation::vec3 m_destination{};
    foundation::vec3 m_last_origin{};
    bool m_has_destination{};
    bool m_walking{};
    bool m_recording_active{};

    // Movement keys.
    owned_control m_forward{}, m_back{}, m_left{}, m_right{}, m_duck{}, m_jump{};
    // Auto scope: the secondary attack tap and the weapon switch that leaves the scope.
    owned_control m_scope{};
    // Auto knife: the knife slot's secondary attack, held for one swing at a time.
    owned_control m_knife_attack{};
    std::uintptr_t m_knife_target{};
    // Close-range commitment: once the knife is within stab range, keep the slot out until this target dies or leaves
    // the hysteresis leash. The lock is set before the draw and the gun restore refuses to run while it is held, so
    // the primary cannot win back the slot during a point-blank chase.
    bool m_knife_locked{};
    static constexpr float k_knife_lock_enter_range{110.0f};
    static constexpr float k_knife_lock_leash{1.35f};
    clock::time_point m_knife_next_switch{};
    clock::time_point m_knife_next_attack{};
    clock::time_point m_knife_release{};
    // The auto knife switches a gun away; this draws it back when the engagement ends.
    bool m_knife_restore{};
    std::uintptr_t m_knife_restore_weapon{}; // the gun in hand before the knife
    clock::time_point m_knife_restore_at{};
    int m_knife_restore_attempts{};
    // Per enemy, where it was first observed and whether it has moved since. A target that moved at any point is
    // never treated as AFK for the knife; the record is refreshed when the pawn respawns or is missing for a while.
    struct knife_watch
    {
        foundation::vec3 anchor{};
        foundation::vec3 last{};
        clock::time_point seen{};
        clock::time_point still_since{};
        clock::time_point respawn_until{}; // no knife selection before this (post-respawn grace)
        float spawn{};                     // m_flLastSpawnTimeIndex: a new value is a new life
        bool moved{true};
        bool dead{}; // kept across a death so the next life can be told apart from the old one
    };
    [[nodiscard]] static bool knife_grace_ok(const knife_watch& watch, clock::time_point now) noexcept
    {
        return !watch.dead && now >= watch.respawn_until;
    }
    [[nodiscard]] static bool knife_still_ok(const knife_watch& watch, clock::time_point now) noexcept
    {
        return !watch.moved && now - watch.still_since >= std::chrono::milliseconds(1200);
    }
    mutable std::mutex m_knife_watch_mutex{};
    std::unordered_map<std::uintptr_t, knife_watch> m_knife_watch{};
    clock::time_point m_knife_threat_until{}; // somebody else was in sight: the gun stays out this long
    void reload_empty_gun(clock::time_point now);
    clock::time_point m_draw_next{};
    int m_draw_attempts{};
    bool m_scope_wanted{};
    scope_state m_scope_state{scope_state::idle};
    std::uintptr_t m_scope_target{}; // the enemy the scope was put up for
    int m_scope_attempts{};          // retries of the current switch or scope tap
    clock::time_point m_scope_release_at{};
    clock::time_point m_scope_next{};
    std::vector<std::uint16_t> m_gated_keys{};
    clock::time_point m_player_until{}; // the player moved on their own: their keys win until then

    // Jump or ladder in progress on the action at m_action_index.
    std::size_t m_action_index{static_cast<std::size_t>(-1)};
    clock::time_point m_action_started{};
    clock::time_point m_jump_pressed{};
    int m_jump_attempts{};
    bool m_left_ground{};
    std::set<std::pair<std::uint32_t, std::uint32_t>> m_banned{}; // crossings that failed this life

    // Progress watch: off the line, or pressing keys without getting anywhere.
    clock::time_point m_off_path_since{};
    clock::time_point m_stuck_since{};
    int m_stuck_stage{};
    foundation::vec3 m_stuck_jump_at{};  // where the last stuck jump was tried
    clock::time_point m_last_walk_tick{}; // the last tick the route was actually driven
    int m_replans_here{};
    foundation::vec3 m_stuck_at{};
    clock::time_point m_stuck_jump_until{};

    // Planning.
    std::uintptr_t m_pawn{};
    clock::time_point m_player_unavailable_since{};
    bool m_was_alive{};
    foundation::vec3 m_previous_origin{};
    bool m_previous_origin_valid{};
    foundation::vec3 m_heading{}; // smoothed walking direction
    std::deque<foundation::vec3> m_recent{};
    std::uintptr_t m_hunt_target{};
    std::uintptr_t m_hunt_skip{}; // no way to this one was found: left out for a while
    clock::time_point m_hunt_skip_until{};
    foundation::vec3 m_hunt_planned_at{};
    clock::time_point m_next_hunt_plan{};
    clock::time_point m_next_plan{};
    diagnostics::rate_gate m_idle_note{std::chrono::seconds(3)};
    std::uint32_t m_idle_reason{}; // the last one written to the journal, and when
    clock::time_point m_idle_noted_at{};
    std::mt19937 m_random{std::random_device{}()};

    // Fire. The flames are read again every tick; empty while Avoid Fire is off.
    std::vector<foundation::vec3> m_flames{};
    foundation::vec3 m_fire_way{}; // the way out of the fire being stood in
    clock::time_point m_next_fire_way{};
    std::atomic<std::int64_t> m_leaving_fire_at{}; // clock ticks; Auto Stop reads it on other workers
    clock::time_point m_next_fire_plan{};
    bool m_fire_replan{}; // stepped out of a fire: the old route may start on its other side

    // Doors and breakables.
    obstacle m_obstacle{};
    std::uintptr_t m_noted_obstacle{};                                    // the last one written to the journal
    std::unordered_map<std::uintptr_t, clock::time_point> m_used_doors{}; // doors opened, when
    std::uintptr_t m_blocked_by{}; // the obstacle being dealt with, and since when
    clock::time_point m_blocked_since{};
    std::unordered_map<std::uintptr_t, clock::time_point> m_ignored_obstacles{}; // would not open or break, when

    std::atomic<foundation::vec3> m_render_obstacle{}; // the obstacle's centre for drawing, zero when none
    clock::time_point m_next_obstacle_scan{};
    clock::time_point m_next_use{};
    clock::time_point m_next_attack{};
    clock::time_point m_attack_release{};
    bool m_attack_down{};

    // View control.
    foundation::vec3 m_view_observed{};
    bool m_view_observed_valid{};
    foundation::vec2 m_view_pending{};  // degrees sent but not yet seen in the view (x pitch, y yaw)
    foundation::vec2 m_view_velocity{}; // deg/s
    // The hand: a turn in progress (minimum-jerk, see features/aimbot/flick_profile.hpp) towards `m_turn_goal`.
    bool m_turn_active{};
    float m_turn_progress{};
    float m_turn_duration{};
    float m_turn_curve{};
    foundation::vec2 m_turn_goal{};  // pitch, yaw the turn was planned for
    foundation::vec3 m_turn_point{}; // the spot the last turn went to
    foundation::vec2 m_mouse_remainder{};
    clock::time_point m_view_resume_at{};
    clock::time_point m_view_ramp_from{};
    clock::time_point m_view_last_step{};
    std::chrono::milliseconds m_view_pause{};
    bool m_view_holding{};
    std::uintptr_t m_view_target{}; // what the aimbot held when the view was taken
    float m_noise_phase{};
    walk_logic::recoil_follow m_recoil_follow{};
    // Smooth Aim and Relaxed Walking.
    walk_logic::smooth_hand m_smooth_hand{};
    float m_relaxed{};             // how strong Relaxed Walking is on this tick, 0..1
    bool m_fought{};                 // the last tick was a fight
    clock::time_point m_pause_until{}; // stands until then: after a fight or at a stop
    bool m_pause_look{};             // looks at the corners meanwhile
    foundation::vec3 m_pause_point{};
    foundation::vec3 m_aim_punch{}; // the last one read; the game rewrites it while it is being copied
    float m_rest_pitch{4.0f};

    // Fighting.
    std::int32_t m_last_health{};
    clock::time_point m_hit_at{};
    std::uintptr_t m_fight_target{};
    // The previous fight point, kept as hitbox and candidate indices so the hand does not hop between neighbouring
    // multipoints. Movement worker only; reset with the target.
    std::uintptr_t m_fight_aim_pawn{};
    int m_fight_aim_hitbox{-1};
    int m_fight_aim_candidate{-1};
    clock::time_point m_fight_seen_at{};
    // How long the fight has gone without a shot from a weapon that could have fired.
    std::uintptr_t m_quiet_target{};
    std::int32_t m_quiet_shots{-1};
    clock::time_point m_quiet_since{};
    // Prediction: the fight target's motion, and when its newest world sample arrived.
    walk_logic::target_motion m_motion{};
    std::shared_ptr<const std::vector<game::player_snapshot>> m_motion_world{};
    clock::time_point m_motion_at{};
    // Show Prediction: one guess per living enemy and world sample, whatever the walk bot does. The movement worker
    // writes the list, the render thread copies it under the lock.
    struct prediction_view
    {
        std::uintptr_t pawn{};
        foundation::vec3 offset{};
        bool measured{};    // the two errors below mean something
        float error_with{}; // average miss of the prediction, in units
        float error_without{};
    };
    struct prediction_frame
    {
        std::shared_ptr<const std::vector<game::player_snapshot>> players{};
        std::vector<prediction_view> enemies{};
        float lead{}; // seconds
        clock::time_point at{};
    };
    struct prediction_track
    {
        walk_logic::target_motion motion{};
        walk_logic::prediction_meter meter{};
    };
    std::unordered_map<std::uintptr_t, prediction_track> m_prediction_tracks{};
    std::shared_ptr<const std::vector<game::player_snapshot>> m_prediction_world{};
    mutable std::mutex m_prediction_mutex{};
    prediction_frame m_prediction_frame{};
    std::uintptr_t m_fight_react_target{}; // the enemy being registered before the fight starts
    clock::time_point m_fight_react_until{};
    clock::time_point m_react_until{};
    foundation::vec3 m_react_point{};
    foundation::vec3 m_step_back{};       // the way back while blinded
    clock::time_point m_step_back_next{}; // when it is checked again
    // The enemy that was fought and went out of sight: where it was last seen. Never where it is now.
    std::uintptr_t m_lost_target{};
    foundation::vec3 m_lost_point{};  // the hitbox aimed at
    clock::time_point m_lost_at{};
    bool m_blind{};
    clock::time_point m_blind_since{};
    float m_evade_side{1.0f};
    clock::time_point m_evade_next{}; // how soon the evade side may flip again (both sides blocked)

    // Auto buy and auto reload.
    std::vector<std::uint16_t> m_buy_queue{};
    clock::time_point m_next_buy_key{};
    bool m_buy_deathmatch{}; // the keys being typed are a deathmatch purchase
    // The first key of the sequence was sent and the buy menu has not opened yet (m_bIsBuyMenuOpen).
    bool m_buy_waiting_menu{};
    clock::time_point m_buy_first_key{};
    bool m_buy_opened{}; // the menu is open because of this feature, which also has to close it
    int m_buy_closes{};
    bool m_buy_again{}; // the menu never opened this round: one more try
    int m_buy_tries{};
    clock::time_point m_buy_retry_at{};
    // Where the feet were when they last made real headway: the stuck test by displacement. Speed alone misses
    // counter-strafing on one spot (the velocity flips back and forth and stays high).
    walk_logic::headway m_headway{};
    clock::time_point m_runup_until{}; // stepping back from a gap's edge to run at it again
    int m_runups{};
    std::unordered_set<std::uint32_t> m_unreachable{}; // destination areas the bot got stuck on the way to
    // Prefire: the corner held (where the way to the nearest hidden enemy goes round a wall), since when, and when it
    // is worked out again.
    foundation::vec3 m_prefire_point{};
    bool m_prefire_valid{};
    std::uintptr_t m_prefire_enemy{};
    clock::time_point m_prefire_since{};
    clock::time_point m_prefire_next{};
    // Ladder climbing: the highest the feet got and when they last rose (a stall under a ceiling ends the climb).
    float m_ladder_peak_z{};
    clock::time_point m_ladder_exit_since{}; // leaving the top of the ladder since
    clock::time_point m_ladder_rising_at{};
    // Per-plan variation so two walks between the same points differ: a seed for random area weights, the side of
    // wide passages the line keeps to (-1 right .. 1 left) and how wide corners are taken.
    std::uint32_t m_route_seed{};
    float m_route_lane{};
    float m_route_corner_margin{10.0f};
    // A tapped key is held for a few frames, then released here. Only a key Auto Buy typed holds the movement while
    // it is down; a slot or reload tap from another automation must not look like a purchase.
    std::uint16_t m_tapped_key{};
    bool m_buy_tap{};
    clock::time_point m_tapped_release{};
    std::uint64_t m_life{}; // counts spawns (CS2 keeps the same pawn across lives)
    std::uint64_t m_bought_life{};
    std::uint64_t m_bought_life_round{};
    int m_bought_round{-1};
    clock::time_point m_spawned_at{};
    float m_spawn_time{};
    clock::time_point m_next_reload_check{};
    clock::time_point m_reload_cooldown{};

    // Auto Weapon Switch. The phase machine owns the weapon slot from the release handshake until the switch back or
    // the give-up path, and releases it on every exit. Dry latches are per weapon handle and clear only after that
    // weapon is read with ammo again. The counters cap automatic switches per dry engagement and in a rolling window.
    enum class auto_switch_phase : std::uint8_t
    {
        idle,
        releasing,
        waiting,
        verifying,
        return_release,
        return_verify,
        reload_verify,
    };
    auto_switch_phase m_auto_switch_phase{auto_switch_phase::idle};
    std::uintptr_t m_auto_switch_source{};
    std::uintptr_t m_auto_switch_target{};
    std::uint32_t m_auto_switch_source_type{};
    std::uint32_t m_auto_switch_target_type{};
    std::uint16_t m_auto_switch_source_slot{};
    std::uint16_t m_auto_switch_target_slot{};
    clock::time_point m_auto_switch_started{};
    clock::time_point m_auto_switch_action_at{};
    clock::time_point m_auto_switch_verify_at{};
    clock::time_point m_auto_switch_next_attempt{};
    clock::time_point m_auto_switch_owner_grace_until{};
    int m_auto_switch_attempts{};
    std::uintptr_t m_auto_switch_nudged{};
    // The main weapon a switch left behind. It is drawn again (and reloaded) once nobody is around.
    clock::time_point m_auto_switch_switched_at{}; // to the pistol; the way back waits Switch Back from here
    int m_auto_switch_home_attempts{};
    clock::time_point m_auto_switch_engaged_at{};
    bool m_auto_switch_stand_down{};
    bool m_auto_switch_both_dry_logged{};

    // Recording.
    walk_logic::recording m_recording{};
    bool m_record_key_was_down{true}; // a key held at startup must be pressed again before it records
    std::string m_recordings_map{};
    int m_recordings_team{};
    std::vector<walk_logic::recording> m_recordings{};
    std::shared_ptr<const std::vector<walk_logic::recording>> m_recordings_shown{}; // for drawing, under m_route_mutex

    // Nav mesh drawing: which edges were last seen from the eye (render thread only).
    std::vector<std::uint8_t> m_edge_visible{};
    std::size_t m_edge_cursor{};
    const void* m_edge_graph{};
};

walk_bot_t& walk_bot();
} // namespace features::misc
