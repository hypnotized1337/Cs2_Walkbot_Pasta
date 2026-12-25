#pragma once

#include <simulation/ballistics.hpp>
#include <simulation/seed_reaction.hpp>
#include <simulation/seed_timing.hpp>
#include <config/settings.hpp>
#include <features/aimbot/pistol_cadence.hpp>
#include <features/aimbot/command_ring.hpp>
#include <features/aimbot/spray_gate.hpp>
#include <features/aimbot/trigger_debug.hpp>
#include <diagnostics/rate_gate.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <config/combat.hpp>
#include <foundation/math/vector.hpp>
#include <foundation/math/random.hpp>
#include <game/state/entities.hpp>
#include <game/body/body.hpp>
#include <foundation/math/interpolation.hpp>
#include <render/draw.hpp>
#include <vector>

namespace simulation::shot_trace
{
struct ray_sample;
}

namespace features::aimbot
{
// The walk bot's autofire: while set, the trigger bot runs (with its own settings) as if enabled and held.
inline std::atomic<bool> g_walk_autofire{false};
// While the walk bot is fighting, the aim part it currently targets (a config::combat_profile::aim_part bit). The
// autofire fires on that part instead of the triggerbot's own selection so its shots follow the walk bot's aim. 0
// keeps the triggerbot's own selection.
inline std::atomic<int> g_walk_autofire_parts{0};
// Beta spray: while set, the walk bot's autofire holds the trigger on an SMG, rifle or machine gun. The walk bot's
// own aim owns the target and the impact point; the spray only mirrors that lock (g_walk_autofire_parts) and never
// traces for targets itself.
inline std::atomic<bool> g_walk_autofire_spray{false};
// Auto Weapon Switch release handshake. The movement worker sets hold_aim, clears ack, then raises request. The combat
// worker resets the aimbot (spray, trigger, seed press, scheduled shot, RCS, pending mouse and aim tracking), lowers the
// ack, and keeps the aim tick out while hold_aim is set. The movement worker aborts the switch if the ack does not
// arrive within its timeout, so a stopped or busy combat worker cannot leave the slot half-owned.
inline std::atomic<bool> g_weapon_switch_hold_aim{false};
inline std::atomic<bool> g_weapon_switch_release_request{false};
inline std::atomic<bool> g_weapon_switch_release_ack{false};
// When the walk bot last published the part mask and its aim error. The spray must not trust a lock or an error that
// stopped updating: a stopped movement worker would otherwise leave the attack held on a frozen frame.
inline std::atomic<std::int64_t> g_walk_autofire_parts_at{0};
inline std::atomic<std::int64_t> g_walk_autofire_aim_at{0};
// The walk bot's own angular error to the hitbox it is aiming at, in degrees, and how far it moved the view this tick.
// valid is false when the fight hand is not steering (turn camera off, view blocked/foreign, aim pause).
inline std::atomic<float> g_walk_autofire_aim_error{999.0f};
inline std::atomic<float> g_walk_autofire_aim_delta{0.0f};
// How many degrees the aimed hitbox covers at its distance: inside that the crosshair is on it, whatever the limits say.
inline std::atomic<float> g_walk_autofire_aim_size{0.0f};
inline std::atomic<int> g_walk_autofire_aim_px_x{0};
inline std::atomic<int> g_walk_autofire_aim_px_y{0};
inline std::atomic<bool> g_walk_autofire_aim_valid{false};

[[nodiscard]] inline std::int64_t steady_ticks() noexcept
{
    return std::chrono::steady_clock::now().time_since_epoch().count();
}

inline void publish_walk_autofire_parts(const int parts) noexcept
{
    g_walk_autofire_parts.store(parts, std::memory_order_release);
    g_walk_autofire_parts_at.store(steady_ticks(), std::memory_order_release);
}

inline void publish_walk_autofire_aim(const bool valid, const float error_degrees, const float delta_degrees,
                                      const int pixels_x, const int pixels_y,
                                      const float size_degrees) noexcept
{
    g_walk_autofire_aim_size.store(size_degrees, std::memory_order_relaxed);
    g_walk_autofire_aim_error.store(error_degrees, std::memory_order_relaxed);
    g_walk_autofire_aim_delta.store(delta_degrees, std::memory_order_relaxed);
    g_walk_autofire_aim_px_x.store(pixels_x, std::memory_order_relaxed);
    g_walk_autofire_aim_px_y.store(pixels_y, std::memory_order_relaxed);
    g_walk_autofire_aim_valid.store(valid, std::memory_order_release);
    g_walk_autofire_aim_at.store(steady_ticks(), std::memory_order_release);
}

// One RCS input flush moves at most this many pixels; a larger correction stays pending for the next tick.
inline constexpr int k_rcs_max_pixels_per_tick{24};

using simulation::ballistics_t;

enum class combat_block_reason : std::uint8_t
{
    none,
    inactive,
    airborne,
    flashed,
    smoke,
    wall,
    invulnerable,
    weapon_not_ready,
    reloading,
    accuracy,
    hitchance,
    damage,
};

struct combat_frame
{
    std::uint64_t sequence{};
    std::chrono::steady_clock::time_point timestamp{};
    foundation::matrix4 camera{};
    foundation::vec3 eye{};
    foundation::vec3 view_angles{};
    std::uintptr_t local_pawn{};
    float flash_alpha{};
    ballistics_t::context weapon{};
    std::shared_ptr<const std::vector<game::player_snapshot>> targets{};
};

class aimbot_t
{
public:
    void on_render(render::draw::draw_list& draw_list);
    void tick();
    void reset();
    void seed_tick(ballistics_t& seed_shared);
    void reset_seed();
    [[nodiscard]] bool seed_hot_path_requested() const noexcept;
    [[nodiscard]] int seed_observed_tick() const noexcept { return m_seed_last_tick; }
    [[nodiscard]] std::chrono::steady_clock::time_point seed_tick_observed_at() const noexcept
    {
        return m_seed_tick_observed_at;
    }
    [[nodiscard]] bool seed_input_pending() const noexcept { return m_trigger_held; }
    // When the aimbot last held a target or the trigger (steady_clock ticks, 0 = never). Features that also turn the
    // view keep their hands off around it.
    [[nodiscard]] std::int64_t view_engaged_ticks() const noexcept
    {
        return m_view_engaged_ticks.load(std::memory_order_acquire);
    }
    // The pawn the aimbot or the trigger last held (0 = none).
    [[nodiscard]] std::uintptr_t view_engaged_target() const noexcept
    {
        return m_view_engaged_target.load(std::memory_order_acquire);
    }
    // When a concrete view target was last published (steady_clock ticks, 0 = never). Unlike view_engaged_ticks(),
    // this does not advance while the trigger is held without a valid target.
    [[nodiscard]] std::int64_t view_target_ticks() const noexcept
    {
        return m_view_target_ticks.load(std::memory_order_acquire);
    }
    // The target the previous combat tick selected with the aimbot or triggerbot (0 = none). Auto-crouch reads this
    // before the next aim tick and holds the duck for it.
    [[nodiscard]] std::uintptr_t current_engaged_target() const noexcept
    {
        return m_current_engaged_target.load(std::memory_order_acquire);
    }
    // The combat worker fills the trigger decision trace; the render thread only reads this snapshot.
    [[nodiscard]] trigger_debug::snapshot trigger_debug_snapshot() const;
    void sync_seed_phase(int tick, std::chrono::steady_clock::time_point observed_at) noexcept
    {
        if (simulation::seed_timing::observe_phase(tick, observed_at, m_seed_phase_tick, m_seed_phase_tick_at,
                                                   m_seed_phase_sampled_at, m_seed_phase_observation))
        {
            m_seed_phase_receipt.feedback_valid = false;
            m_seed_network_window.early_streak = m_seed_network_window.late_streak = 0;
        }
    }

private:
    struct target
    {
        const game::player_snapshot* player{};
        game::skeleton_reader::data bones{};
        foundation::vec3 aim_point{};

        foundation::vec3 aim_offset{};
        int hitbox{-1};
        int bone{-1};
        int hitgroup{-1};
        foundation::vec3 point{};
        float damage{};
        float fov{};
        bool penetrated{};
    };

    [[nodiscard]] target choose_target(const foundation::vec3& eye_pos, const foundation::vec3& view_angles,
                                       const std::vector<game::player_snapshot>& players,
                                       const config::combat_profile::resolved_config& cfg,
                                       bool enforce_fov = true) const;
    [[nodiscard]] foundation::vec3 get_aim_point(const foundation::vec3& eye_pos, const foundation::vec3& view_angles,
                                                 const game::player_snapshot& player,
                                                 const game::skeleton_reader::data& bones,
                                                 const config::combat_profile::resolved_config& cfg, bool enforce_fov,
                                                 float& out_damage, int& out_hitbox, int& out_bone,
                                                 bool& out_penetrated, foundation::vec3& out_offset) const;
    // Whether this candidate is the bone-local point the last aim pass used. Keeping the point in bone space makes it
    // stable while the target moves and rotates.
    [[nodiscard]] bool sticky_aim_point(std::uintptr_t pawn, int bone,
                                        const foundation::vec3& offset) const noexcept;

    [[nodiscard]] float get_fov(const foundation::vec3& view_angles, const foundation::vec3& eye_pos,
                                const foundation::vec3& target_pos) const;
    [[nodiscard]] float screen_radius_for_fov(const foundation::vec3& eye_pos, const foundation::vec3& view_angles,
                                              float fov_degrees) const;

    void draw_penetration_crosshair(render::draw::draw_list& draw_list, const foundation::vec3& eye_pos,
                                    const foundation::vec3& view_angles,
                                    const config::combat_profile::resolved_config& cfg, float current_time);
    void draw_fov_ring(render::draw::draw_list& draw_list, const foundation::vec3& eye_pos,
                       const foundation::vec3& view_angles, const config::combat_profile::aimbot& cfg);
    void aimbot(const foundation::vec3& eye_pos, const foundation::vec3& view_angles, const target& tgt,
                const config::combat_profile::aimbot& cfg);
    void recoil_control(const config::combat_profile::aimbot& cfg, bool defer_input);
    void flush_recoil_input();

    // Steps of tick(), in the order it runs them.
    void update_revolver_pre_cock(const ballistics_t::context& ctx, const config::combat_profile::triggerbot& cfg);
    void press_auto_pistol(const ballistics_t::context& ctx, std::chrono::steady_clock::time_point now);
    [[nodiscard]] static float crosshair_enemy_distance();
    void release_finished_press(const ballistics_t::context& ctx, std::chrono::steady_clock::time_point now);
    // Autospray: holds attack while the walk bot's aim reports a target and the weapon can fire, releases on the
    // first tick either is gone. Returns true while the spray owns the attack button.
    [[nodiscard]] bool update_autospray(const ballistics_t::context& ctx);
    void end_autospray() noexcept;
    // The walk bot's own aim moves the camera during autofire and now closes its loop on the game's predicted impact
    // point (base view + bullet-scale punch). RCS must stand down so only one hand corrects recoil.
    [[nodiscard]] static bool walk_aim_owns_recoil() noexcept
    {
        return g_walk_autofire.load(std::memory_order_acquire);
    }
    void observe_shots_fired(std::uintptr_t pawn);
    [[nodiscard]] bool select_and_aim(const combat_frame& frame, const config::combat_profile::resolved_config& cfg,
                                      bool visual_scan_requested, bool visual_scan_due);
    void publish_indicator(const config::combat_profile::aimbot& cfg, const foundation::vec3& eye,
                           const target& picked);
    void cancel_scheduled_trigger();
    void reset_aim_tracking();

    struct trigger_result
    {
        const game::player_snapshot* player{};
        game::skeleton_reader::data bones{};
        int hitbox{-1};
        int hitgroup{-1};
        foundation::vec3 point{};
        float damage{};
        bool penetrated{};
    };

    // `focus_pawn` is the enemy the game reports under the crosshair. When the camera ray misses every capsule, the
    // trace falls back to the nearest allowed hitbox of that pawn instead of reporting no target.
    [[nodiscard]] trigger_result trace_direction(const foundation::vec3& eye_pos, const foundation::vec3& direction,
                                                 const std::vector<game::player_snapshot>& players,
                                                 const config::combat_profile::triggerbot& cfg, int hitbox_parts,
                                                 std::uintptr_t focus_pawn = 0,
                                                 trigger_debug::frame* trace = nullptr) const;
    void triggerbot(const foundation::vec3& eye_pos, const foundation::vec3& view_angles,
                    const std::vector<game::player_snapshot>& players, const config::combat_profile::triggerbot& cfg);

    enum class seed_prediction_phase : std::uint8_t
    {
        current,
        ambiguous,
        next,
    };

    struct seed_shot_sample
    {
        int tick{};
        foundation::vec3 hash_angles{};
        foundation::vec3 direction_angles{};
        float fraction{};
        foundation::vec3 punch{};
    };

    struct seed_shot_plan
    {
        seed_prediction_phase phase{seed_prediction_phase::current};
        seed_shot_sample current{};
        seed_shot_sample next{};

        std::uint64_t source_key{};
        int source_tick{-1};
        foundation::vec3 source_angles{};
        foundation::vec3 prepared_punch{};
    };

    struct seed_angle_history_entry
    {
        int tick{-1};
        foundation::vec3 hash_angles{};
    };

    struct seed_target_state
    {
        std::chrono::steady_clock::time_point acquired_at{};
        std::chrono::steady_clock::time_point last_seen_at{};
    };

    [[nodiscard]] std::optional<seed_shot_plan>
    build_seed_plan(std::uintptr_t pawn, const foundation::vec3& view_angles, bool host_session, int seed_tick,
                    std::chrono::steady_clock::time_point now, bool memoize,
                    const simulation::seed_window::recoil_pair* snapshot_recoil = nullptr);
    [[nodiscard]] static bool possible_seed_match(const seed_shot_plan& plan, const std::pair<bool, bool>& matches);
    [[nodiscard]] static bool safe_seed_match(const seed_shot_plan& plan, const std::pair<bool, bool>& matches);

    // Steps of the seed trigger pipeline, in the order seed_tick runs them (aimbot_seed.cpp).

    // The local player a candidate shot is fired from: weapon state, eye and velocity at one seed tick.
    struct seed_shooter
    {
        const ballistics_t::context& weapon;
        foundation::vec3 eye{};
        foundation::vec3 velocity{};
        int tick{};
    };
    // Releases whichever input holds the seed shot (primary, secondary or the F24 proxy key) and forgets the press.
    void end_seed_press();
    // A shot the game consumed since the previous poll ends the held press and confirms the phase receipt.
    void observe_consumed_shot(std::uintptr_t pawn, int seed_tick, int shots_fired,
                               std::chrono::steady_clock::time_point now, bool tracing);
    // Matches the server's shot time with the submitted press to learn the network delivery window.
    void update_network_receipt(std::uintptr_t controller, std::chrono::steady_clock::time_point now);
    // Whether one predicted shot (every pellet of it) hits the target under the trigger's damage policy.
    [[nodiscard]] static bool seed_sample_hits(ballistics_t& ballistics, const config::combat_profile::triggerbot& cfg,
                                               const std::vector<game::player_snapshot>& candidates,
                                               const seed_shooter& shooter, std::uintptr_t target_pawn,
                                               int required_hitbox, const seed_shot_sample& sample,
                                               simulation::shot_trace::ray_sample* traced_ray);
    // seed_sample_hits for the current and next tick candidates the plan needs.
    [[nodiscard]] static std::pair<bool, bool> seed_plan_hits(ballistics_t& ballistics,
                                                              const config::combat_profile::triggerbot& cfg,
                                                              const std::vector<game::player_snapshot>& candidates,
                                                              const seed_shooter& shooter, std::uintptr_t target_pawn,
                                                              int required_hitbox, const seed_shot_plan& plan,
                                                              simulation::shot_trace::ray_sample* traced_ray);
    struct restricted_target
    {
        std::uintptr_t pawn{};
        int hitbox{-1};
    };
    // Restricted mode only fires at the hitbox the unspread ray already crosses first.
    [[nodiscard]] static std::optional<restricted_target>
    find_restricted_target(ballistics_t& ballistics, const config::combat_profile::triggerbot& cfg,
                           const std::vector<game::player_snapshot>& players, const foundation::vec3& eye,
                           const seed_shot_plan& plan, int local_team, bool free_for_all);

    foundation::damped_value m_fov_alpha{};
    foundation::scalar_transition m_pen_color_tween{};
    bool m_pen_color_can_pen{false};
    foundation::source_random m_rng{};
    bool m_rng_seeded{false};
    mutable std::mutex m_indicator_mutex{};
    foundation::vec3 m_indicator_point{};
    float m_indicator_fov{};
    std::chrono::steady_clock::time_point m_indicator_time{};
    std::chrono::steady_clock::time_point m_next_visual_scan{};
    std::uintptr_t m_indicator_pawn{};
    std::uintptr_t m_indicator_bone_cache{};
    int m_indicator_bone{-1};
    foundation::vec3 m_indicator_offset{};

    foundation::vec2 m_aim_error{};

    int m_aim_last_input_sequence{-1};
    foundation::vec3 m_aim_last_camera_angles{};
    foundation::vec3 m_aim_sent_since_sample{};
    std::chrono::steady_clock::time_point m_aim_pending_since{};
    foundation::vec3 m_aim_virtual_angles{};
    bool m_aim_virtual_angles_valid{};
    float m_aim_degrees_per_pixel{};
    float m_aim_degrees_candidate{};
    int m_aim_degrees_confirmations{};

    // Humanization state: each approach to a target gets its own parameters.
    std::uintptr_t m_aim_pawn{};
    std::shared_ptr<const std::vector<game::player_snapshot>> m_aim_selection_world{};
    target m_aim_selection_target{};
    foundation::vec3 m_aim_selection_view{};
    std::uintptr_t m_aim_selection_weapon{};
    std::chrono::steady_clock::time_point m_aim_selection_at{};
    int m_aim_last_bone{-1};
    foundation::vec3 m_aim_last_offset{};
    std::chrono::steady_clock::time_point m_aim_last_call{};
    std::chrono::steady_clock::time_point m_aim_last_seen{};
    std::chrono::steady_clock::time_point m_aim_reaction_until{};
    float m_aim_ramp{};        // hand acceleration 0..1
    float m_aim_flick_speed{}; // deg/s of the current large turn
    // The current flick: a planned hand movement over the angle the target was away when it started.
    bool m_flick_active{};
    float m_flick_progress{};    // 0..1 of its duration
    float m_flick_duration{};    // s
    float m_flick_bias{};        // where the hand lands: below 0 short of the target, above past it
    float m_aim_initial_dist{};  // angular distance when the target was acquired
    float m_aim_curve{};         // arc magnitude and side
    float m_aim_overshoot{1.0f}; // overshoot multiplier
    float m_aim_wander_phase{};
    float m_aim_wander_freq{};
    float m_aim_tracking_lag{};
    // Recoil compensation: m_rcs_applied is the correction already injected for this burst, so each tick sends only
    // the difference to the freshly read punch. One layer, no stacked smoothing.
    foundation::vec3 m_rcs_applied{};
    foundation::vec2 m_rcs_mouse_error{};
    foundation::vec2 m_rcs_pending_mouse{};
    std::chrono::steady_clock::time_point m_rcs_last_call{};
    std::chrono::steady_clock::time_point m_rcs_last_input_time{};
    int m_rcs_last_input_sequence{-1};
    std::uintptr_t m_rcs_weapon{};
    int m_rcs_shots{};       // shots fired in this attack, from m_iShotsFired; reset with the spray
    int m_rcs_last_fired{-1};
    bool m_rcs_active{false}; // compensation is being applied this burst
    std::uint64_t m_combat_sequence{};

    foundation::vec3 m_aim_previous_relative_velocity{};
    foundation::vec3 m_aim_relative_acceleration{};
    bool m_aim_velocity_valid{};
    int m_aim_simulation_tick{-1};
    float m_aim_simulation_time{};
    int m_aim_velocity_samples{};

    bool m_trigger_held{false};
    enum class spray_state : std::uint8_t
    {
        idle,
        spraying,
    };
    spray_state m_spray_state{spray_state::idle};
    std::uintptr_t m_spray_weapon{};
    spray_gate m_spray_gate{};
    // The last time the held trigger was seen to shoot, or could not have.
    std::int32_t m_spray_shots{-1};
    std::chrono::steady_clock::time_point m_spray_shot_at{};
    std::chrono::steady_clock::time_point m_spray_press_after{}; // a press the game missed is sent again after this
    // Opt-in spray diagnostics. A row is captured at the start of the next combat tick, so it describes the tick
    // that just ran; the file is written when the spray releases.
    struct spray_log_row
    {
        float t_ms{};
        float dt_ms{};
        int spraying{};
        int attack_held{};
        float lock_age_ms{};
        float view_pitch{};
        float view_yaw{};
        float base_pitch{};
        float base_yaw{};
        int punch_valid{};
        float punch_x{}; // raw aim punch, before the game's bullet scale
        float punch_y{};
        float punch_scale{};
        float impact_pitch{};
        float impact_yaw{};
        float impact_error{};
        float aim_error{};
        float aim_age_ms{};
        int aim_valid{};
        int shots_fired{};
        float rcs_pitch{};
        float rcs_yaw{};
        float pending_x{};
        float pending_y{};
        int rcs_px_x{};
        int rcs_px_y{};
        int aim_px_x{};
        int aim_px_y{};
        float aim_delta{};
        int rcs_order{}; // 1: RCS was folded in before the aim error was measured
        int rcs_owner{}; // 1: the walk bot's aim owns recoil; 0: RCS does
        int rcs_enabled{};
        int rcs_start_bullet{};
        float rcs_strength_pitch{};
        float rcs_strength_yaw{};
        float rcs_response_ms{};
    };
    std::vector<spray_log_row> m_spray_log{};
    std::chrono::steady_clock::time_point m_spray_log_start{};
    std::chrono::steady_clock::time_point m_spray_log_last{};
    bool m_spray_log_active{};
    foundation::vec3 m_spray_log_rcs_delta{};
    foundation::vec2 m_spray_log_rcs_pixels{};
    void begin_spray_log();
    void capture_spray_log(bool release_row = false);
    void write_spray_log() noexcept;
    std::atomic<std::int64_t> m_view_engaged_ticks{};
    std::atomic<std::int64_t> m_view_target_ticks{};
    std::atomic<std::uintptr_t> m_view_engaged_target{};
    std::atomic<std::uintptr_t> m_current_engaged_target{};
    void note_view_engaged(const std::uintptr_t target) noexcept
    {
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        if (target)
        {
            m_view_engaged_target.store(target, std::memory_order_release);
            m_view_target_ticks.store(now, std::memory_order_release);
        }
        m_view_engaged_ticks.store(now, std::memory_order_release);
    }
    std::chrono::steady_clock::time_point m_trigger_release_time{};
    int m_trigger_press_shots{-1};
    bool m_trigger_shot_scheduled{false};
    std::chrono::steady_clock::time_point m_trigger_fire_time{};
    std::chrono::steady_clock::time_point m_trigger_cooldown_until{};
    diagnostics::rate_gate m_trigger_note{std::chrono::milliseconds(250)};
    struct trigger_debug_runtime
    {
        bool seen{};
        trigger_debug::decision state{trigger_debug::decision::idle};
        trigger_debug::reason why{trigger_debug::reason::unspecified};
        std::uintptr_t pawn{};
        int hitbox{-1};
        int hitgroup{-1};
        int required_parts{};
        float damage{};
        float delay_ms{};
        float cooldown_ms{};
        float target_age_ms{};
        float hitchance{};
        float required_hitchance{};
        float min_damage{};
        int target_health{};
        float state_ms{};
        float on_target_ms{};
        bool on_target{};
        bool stuck{};
        std::chrono::steady_clock::time_point state_since{};
        std::chrono::steady_clock::time_point on_target_since{};
        std::chrono::steady_clock::time_point last_shot{};
        std::chrono::steady_clock::time_point last_update{};
        std::chrono::steady_clock::time_point last_dump{};
        std::array<trigger_debug::target, 24> targets{};
        std::size_t target_count{};
        std::deque<trigger_debug::decision_entry> history{};
    };
    mutable std::mutex m_trigger_debug_mutex{};
    trigger_debug_runtime m_trigger_debug{};
    void publish_trigger_debug(const trigger_debug::frame& frame) noexcept;
    // Each worker that reads user commands keeps its own ring search state.
    command_ring_reader m_recoil_commands{};
    command_ring_reader m_seed_commands{};

    game::player_snapshot m_trigger_target{};
    game::skeleton_reader::data m_trigger_target_bones{};
    foundation::vec3 m_trigger_target_eye{};
    foundation::vec3 m_trigger_target_angles{};
    int m_trigger_target_parts{};
    bool m_trigger_target_valid{};
    bool m_seed_press_active{false};
    bool m_seed_held_secondary{false};
    bool m_seed_held_proxy{false};
    // Auto Pistol. Its clicks share m_trigger_held with the trigger, so the two never click over each other;
    // m_pistol_weapon is the gun the held click is for (0: the held press is not Auto Pistol's).
    pistol_cadence m_pistol_cadence{};
    std::uintptr_t m_pistol_weapon{};
    bool m_pistol_held{false};                                // the player's hold has been taken over
    std::chrono::steady_clock::time_point m_pistol_ready_at{}; // last time the pistol could not fire
    std::chrono::steady_clock::time_point m_pistol_hold_until{}; // keep a click down for one frame
    int m_pistol_shots{-1};                                   // last shot counter seen for this pistol
    std::uintptr_t m_pistol_tracked_weapon{};                 // weapon the player cadence belongs to
    // The walk bot's autofire: whether the planned shot is a rapid one, and when the last rapid one went out.
    bool m_pistol_rapid{false};
    std::chrono::steady_clock::time_point m_pistol_rapid_at{};
    pistol_cadence m_rapid_pistol_cadence{};
    std::uintptr_t m_rapid_pistol_weapon{};
    bool m_revolver_pre_cock_down{false};
    bool m_revolver_committed{false};
    std::uintptr_t m_revolver_weapon{};
    int m_seed_last_shots{-1};
    int m_seed_pending_target_tick{-1};
    std::chrono::steady_clock::time_point m_seed_pending_time{};
    struct network_phase_receipt
    {
        std::uintptr_t weapon{};
        int selected_tick{};
        int phase_us{};
        float previous_shot_time{};
        std::chrono::steady_clock::time_point pressed_at{};
        bool shot_seen{};
        int player_tick{};
        bool feedback_valid{};
    };
    network_phase_receipt m_seed_phase_receipt{};
    simulation::seed_timing::network_phase_window m_seed_network_window{};
    simulation::seed_timing::api_call_budget m_seed_pointer_budget{}, m_seed_key_budget{};

    simulation::seed_reaction m_seed_reaction{};
    int m_seed_memo_sequence{-1};
    float m_seed_memo_pitch{};
    float m_seed_memo_yaw{};

    float m_seed_memo_next_pitch{};
    float m_seed_memo_next_yaw{};
    seed_prediction_phase m_seed_memo_phase{seed_prediction_phase::current};
    std::array<seed_angle_history_entry, 3> m_seed_angle_history{};
    std::size_t m_seed_angle_history_count{};
    int m_seed_phase_tick{-1};
    std::chrono::steady_clock::time_point m_seed_phase_tick_at{};
    std::chrono::steady_clock::time_point m_seed_phase_sampled_at{};
    simulation::seed_timing::phase_observation m_seed_phase_observation{};
    std::unordered_map<std::uintptr_t, seed_target_state> m_seed_targets{};

    std::vector<game::player_snapshot> m_seed_player_buffer{};
    std::uintptr_t m_seed_last_controller{};
    std::uintptr_t m_seed_last_pawn{};
    int m_seed_last_tick{-1};
    int m_seed_last_host_mode{-1};
    std::chrono::steady_clock::time_point m_seed_tick_observed_at{};

    mutable std::shared_ptr<const config::runtime_snapshot> m_runtime_config{};
    float m_last_time{0.0f};
    [[nodiscard]] std::shared_ptr<const config::runtime_snapshot> runtime_config() const noexcept
    {
        auto snapshot = std::atomic_load_explicit(&m_runtime_config, std::memory_order_acquire);
        return snapshot ? snapshot : config::get_runtime_snapshot();
    }
    void refresh_runtime_config() const noexcept
    {
        std::atomic_store_explicit(&m_runtime_config, config::get_runtime_snapshot(), std::memory_order_release);
    }
};

inline aimbot_t& aim()
{
    static aimbot_t value{};
    return value;
}

} // namespace features::aimbot
