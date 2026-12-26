#pragma once

#include <game/input/bindings.hpp>
#include <game/memory/memory_services.hpp>
#include <features/misc/input_lifecycle.hpp>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <iosfwd>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <foundation/math/vector.hpp>
#include <render/draw.hpp>
#include <vector>

namespace features::misc
{

// Shared Auto Weapon Switch / Auto Bonus diagnostic line. Both features write to the same opt-in log so a skipped
// pickup and the switch that caused it can be read in order.
void log_weapon_automation(const char* reason, std::uintptr_t weapon, std::uint32_t type, int clip, bool reloading,
                           const std::string& candidate, const std::string& result, int candidate_clip,
                           bool candidate_reloading, int engagement_changes, int window_changes);

class nade_helper_t
{
public:
    void on_render(render::draw::draw_list& draw_list);
    void tick();
    // True while a lineup throw drives the movement keys; other movement features stand back.
    [[nodiscard]] bool movement_taken() const noexcept { return m_movement_taken.load(std::memory_order_acquire); }

private:
    enum class throw_phase : std::uint8_t
    {
        idle,
        crouching,
        priming,
        running,
        jumping,
        complete,
    };

    using owned_control = input_lifecycle::owned_control;

    // Detached copy of one table row. Strings point into the generated constexpr table, so they outlive any use of
    // this struct.
    struct lineup_view
    {
        const char* name{};
        const char* action{};
        foundation::vec3 position{};
        float pitch{};
        float yaw{};
        std::uint16_t actions{};
        std::uint16_t run_ticks{};
        std::uint8_t after_jump_ticks{};
        float throw_strength{};
        bool manual{};
        float distance{};
    };

    // Pure with respect to feature state: both the render and lineup workers call it so their idea of "nearest
    // lineup" cannot drift apart.
    [[nodiscard]] bool collect(const foundation::vec3& player_pos, std::vector<lineup_view>& out) const;
    [[nodiscard]] static std::uint8_t resolve_kind(std::uintptr_t weapon_vdata);
    // Index of the lineup nearest the crosshair among those armed at the player's current stand point, or -1 when
    // none are.
    [[nodiscard]] int select_armed(const std::vector<lineup_view>& lineups, const foundation::vec3& view_angles) const;
    [[nodiscard]] bool execution_position_ready(const lineup_view& lineup, const foundation::vec3& player_pos) const;
    void reset_lock();

    void aim_at(const lineup_view& lineup, const foundation::vec3& view_angles, float& out_error);
    [[nodiscard]] bool begin_throw(const lineup_view& lineup, std::uintptr_t pawn, std::uintptr_t weapon,
                                   std::uint32_t tick, std::chrono::steady_clock::time_point now);
    [[nodiscard]] bool prime_throw(std::uint32_t tick, std::chrono::steady_clock::time_point now);
    void drive_throw(std::uintptr_t pawn, std::uintptr_t weapon, std::uint32_t tick,
                     std::chrono::steady_clock::time_point now);
    void finish_throw(std::uint32_t tick);
    [[nodiscard]] bool set_control(owned_control& control, bool pressed);
    void release_movement(bool include_jump = true);
    void release_attacks();
    void cancel_throw(bool latch);
    // False during freeze time, the team intro, a paused match or with the buy menu open.
    [[nodiscard]] bool gameplay_allows_throw(std::uintptr_t pawn);

    // Human-readable "hold X, do Y, release" for the marker label, built from the parsed movement flags rather
    // than the raw action text.
    [[nodiscard]] static std::string throw_instruction(const lineup_view& lineup);

    // Shared plaque primitive: dark rounded panel, white title, dimmed subtitle, accent edge. Anchored by the
    // top-centre of the box.
    void draw_text_plaque(render::draw::draw_list& draw_list, float center_x, float top_y, std::string_view title,
                          std::string_view subtitle, const render::draw::rgba& accent, float alpha) const;

    void draw_plaque(render::draw::draw_list& draw_list, const lineup_view& lineup,
                     const foundation::vec2& screen) const;
    void draw_stand_marker(render::draw::draw_list& draw_list, const lineup_view& lineup, bool standing) const;
    void draw_aim_guidance(render::draw::draw_list& draw_list, const lineup_view& lineup,
                           const foundation::vec3& eye_pos, bool selected, bool converged) const;

    foundation::vec2 m_aim_error{};
    foundation::vec2 m_aim_velocity{};
    std::vector<std::uint16_t> m_gated_keys{};
    std::vector<lineup_view> m_render_scratch{};
    std::vector<lineup_view> m_tick_scratch{};
    lineup_view m_active_lineup{};
    throw_phase m_throw_phase{throw_phase::idle};
    owned_control m_forward{};
    owned_control m_walk{};
    owned_control m_duck{};
    owned_control m_jump{};
    owned_control m_attack{};
    owned_control m_attack2{};
    std::uintptr_t m_active_pawn{};
    std::uintptr_t m_active_weapon{};
    std::uint32_t m_phase_tick{};
    std::uint32_t m_run_start_tick{};
    std::uint32_t m_jump_tick{};
    std::chrono::steady_clock::time_point m_phase_started{};
    std::chrono::steady_clock::time_point m_lock_started{};
    std::chrono::steady_clock::time_point m_last_aim_update{};
    const char* m_lock_name{};
    foundation::vec3 m_lock_position{};
    float m_lock_pitch{};
    float m_lock_yaw{};
    bool m_activation_latched{};
    bool m_release_pending{};
    std::atomic<bool> m_movement_taken{};
    std::uintptr_t m_game_rules{};
    std::chrono::steady_clock::time_point m_next_rules_scan{};

    // Distance the aim marker is projected out from the eye. Only affects where the marker is drawn, never the
    // angles that are aimed at.
    static constexpr float k_aim_marker_distance{220.0f};
};

class auto_accept_t
{
public:
    auto_accept_t();
    ~auto_accept_t();
    auto_accept_t(const auto_accept_t&) = delete;
    auto_accept_t& operator=(const auto_accept_t&) = delete;

    void tick();

private:
    enum class click_phase : std::uint8_t
    {
        idle,
        moved,
        pressed,
    };

public:
    // What one pass over the Panorama registry saw: panels read, panels with the CUIPanel vtable, button-class
    // panels among them, panels whose id is the accept button, and accept buttons inside the accept popup. Journaled
    // when it changes; it tells a broken registry walk from a broken button test.
    struct scan_stats
    {
        std::uint32_t panels{}, ui_panels{}, buttons{}, accept_ids{}, accept_layout{};
        [[nodiscard]] bool operator==(const scan_stats&) const = default;
    };

    // Incremental walk over the Panorama panel registry, a chunk per tick. A slot is keyed by (panel, generation):
    // a panel is registered before its id and parent are filled in, and a freed panel can return at the same address.
    struct registry_scan
    {
        std::uint32_t cursor{};
        std::vector<std::uintptr_t> panels{};
        std::vector<std::uint32_t> generations{};
        // Panels that appeared after the first full pass and were not recognised yet: looked at again for a few
        // seconds. Panels present at the first pass are the baseline and are not tracked.
        std::unordered_map<std::uint32_t, std::chrono::steady_clock::time_point> young{};
        bool baseline_done{};
        std::uintptr_t best_panel{};
        std::uint32_t best_generation{};
        scan_stats stats{};
        scan_stats reported{};
    };

private:
    // Panorama engine, panel registry and class table, resolved once per game session.
    struct panorama;
    std::unique_ptr<panorama> m_panorama;
    std::uintptr_t m_signal_identity{};
    std::uintptr_t m_candidate_panel{};
    std::uintptr_t m_clicked_panel{};
    registry_scan m_scan{};
    std::chrono::steady_clock::time_point m_last_blocked_report{};
    click_phase m_click_phase{click_phase::idle};
    std::uintptr_t m_click_window{};
    std::uintptr_t m_click_panel{};
    std::int32_t m_saved_cursor_x{};
    std::int32_t m_saved_cursor_y{};
    std::int32_t m_click_x{};
    std::int32_t m_click_y{};
    bool m_saved_cursor_valid{};
    bool m_clicked_panel_hidden{};
};

class auto_crouch_t
{
public:
    void tick();
    void reset();
    // False while combat must wait for the game to report the duck. The combat worker calls tick() first, then this.
    [[nodiscard]] bool combat_ready() const noexcept { return !m_waiting_for_duck; }

private:
    using owned_control = input_lifecycle::owned_control;

    [[nodiscard]] bool set_duck(bool pressed);

    owned_control m_duck{};
    // The pawn the duck is held for, and when combat last published it. A short grace bridges the gap between
    // combat ticks without keeping the duck after target selection is genuinely lost.
    std::uintptr_t m_engaged_target{};
    std::chrono::steady_clock::time_point m_target_seen_at{};
    // Sight gate. Before crouching, the target must stay exposed from the lower crouched eye; once committed, the
    // duck holds through a narrow angle and is lifted only when the enemy is dead or fully behind cover.
    std::chrono::steady_clock::time_point m_sight_ok_at{};
    std::chrono::steady_clock::time_point m_sight_bad_at{};
    std::chrono::steady_clock::time_point m_waiting_since{};
    bool m_waiting_for_duck{};
    std::chrono::steady_clock::time_point m_walk_fight_at{}; // the walk bot's own aim last had an enemy
    bool m_duck_wait_timed_out{};
};

class auto_bonus_t
{
public:
    enum class weapon_owner : std::uint8_t
    {
        none,
        bonus,
        knife,
        health_shot,
        auto_switch,
    };

    void tick();
    void reset();
    // The existing priorities are preserved: Auto Knife outranks Auto Health Shot, which outranks the bonus pickup.
    // Auto Weapon Switch can only take the slot through its own arbitration checks. While Auto Knife owns the slot,
    // Auto Bonus sends no keys; clearing the knife owner is the green flag that lets Auto Bonus resume.
    void set_auto_knife_active(bool active) noexcept;
    // Raised for the whole knife engagement. Other automations that would draw a weapon or click must keep their hands
    // off while it is set.
    [[nodiscard]] bool auto_knife_active() const noexcept
    {
        return owner() == weapon_owner::knife;
    }
    // Auto Health Shot claims the weapon slot while it draws, injects or restores, so a bonus pickup tap cannot switch
    // the weapon out from under the syringe.
    void set_auto_health_shot_active(bool active) noexcept;
    [[nodiscard]] bool auto_health_shot_active() const noexcept
    {
        return owner() == weapon_owner::health_shot;
    }
    // Auto Weapon Switch holds the slot from the release handshake until it has switched back (or until it gives up),
    // so the pickup tap and the syringe cannot fight it for the slot.
    void set_auto_switch_active(bool active) noexcept;
    [[nodiscard]] bool auto_switch_active() const noexcept
    {
        return owner() == weapon_owner::auto_switch;
    }
    // One owner at a time. Readers use this snapshot instead of consulting separate feature flags.
    [[nodiscard]] weapon_owner owner() const noexcept
    {
        return m_owner.load(std::memory_order_acquire);
    }
    // True while the pickup key is held. Only read from the combat worker (the same thread that ticks Auto Bonus): the
    // health shot waits a held tap out before it starts drawing, so two weapon-switch keys are never in flight.
    [[nodiscard]] bool key_pressed() const noexcept { return m_key.pressed; }

    // Shared dry state. A weapon stays latched until a fresh clip read is above zero; switching, picking it up again
    // or changing its handle does not clear it. Both Auto Weapon Switch and Auto Bonus read the same map.
    void latch_weapon_dry(std::uintptr_t weapon, std::uint32_t type, int clip, const char* reason,
                          int candidate_clip = -1, bool candidate_reloading = false);
    void refresh_weapon_latches();
    [[nodiscard]] bool weapon_dry(std::uintptr_t weapon) const;
    [[nodiscard]] bool has_dry_weapon() const;
    [[nodiscard]] std::string weapon_latch_summary() const;
    // Serializes a pickup tap against an Auto Weapon Switch takeover. The pickup reservation and the auto-switch claim
    // both take m_automation_mutex, so one feature cannot send a second slot key into the other's window.
    [[nodiscard]] bool begin_bonus_tap();
    void end_bonus_tap();
    [[nodiscard]] bool claim_auto_switch_slot();
    [[nodiscard]] bool pickup_tap_pending() const;
    // The gun the last pickup gave, 0 when none is known.
    [[nodiscard]] std::uintptr_t bonus_weapon() const noexcept
    {
        return m_bonus_weapon.load(std::memory_order_acquire);
    }
    // Whether `weapon` is the bonus weapon, or came into the hand by a pickup this worker has not looked at yet. The
    // movement worker asks before it goes back to the main weapon; without the second part it would win that race.
    [[nodiscard]] bool holds_bonus(std::uintptr_t weapon, std::chrono::steady_clock::time_point now) const;
    // Clears the dry map, change history and Auto Bonus hold-off on a new map or life.
    void reset_weapon_automation();

    // Every active-weapon change observed while a weapon is dry, an automation owns the slot, or the auto-switch
    // hold-off is running counts against the shared cap. Both features call this from their own worker.
    bool observe_weapon(std::uintptr_t weapon, std::chrono::steady_clock::time_point now);
    [[nodiscard]] bool weapon_change_stand_down(std::chrono::steady_clock::time_point now);
    [[nodiscard]] int weapon_changes_this_engagement(std::chrono::steady_clock::time_point now);
    [[nodiscard]] int weapon_changes_in_window(std::chrono::steady_clock::time_point now);
    // Auto Weapon Switch calls this while it owns or is resolving the slot. Auto Bonus stays off the pickup key until
    // this deadline plus the dry latch checks below.
    void note_auto_switch_activity(std::chrono::steady_clock::time_point now);
    [[nodiscard]] std::chrono::steady_clock::time_point auto_switch_hold_until() const;

private:
    using owned_control = input_lifecycle::owned_control;

    [[nodiscard]] bool send_key(bool pressed);
    // Claims are priority-aware: a lower-ranked owner never displaces a higher-ranked one. Auto Weapon Switch is the
    // highest rank, but it only claims after its own dry-weapon checks.
    [[nodiscard]] bool claim(weapon_owner next) noexcept;
    void release(weapon_owner expected) noexcept;

    // Records the active weapon a pickup tap produced. The observation runs on the combat worker, the same thread as
    // the tap, so no lock is needed. The remembered weapon survives a menu pause or toggle and is forgotten only on a
    // map/life reset.
    void observe_bonus_weapon(std::chrono::steady_clock::time_point now);
    [[nodiscard]] bool bonus_weapon_needs_time();
    void log_bonus_decision(const char* reason, const char* result, bool force = false);
    void refresh_weapon_engagement(std::chrono::steady_clock::time_point now);

    struct dry_entry
    {
        std::uint32_t type{};
        int clip{};
    };

    owned_control m_key{};
    std::chrono::steady_clock::time_point m_next_tap{};
    std::chrono::steady_clock::time_point m_press_started{};
    std::atomic<weapon_owner> m_owner{weapon_owner::none};
    bool m_auto_knife_was_active{};
    bool m_auto_health_shot_was_active{};
    std::uintptr_t m_tap_weapon{}; // in hand when the key went down; written under m_automation_mutex
    std::vector<std::uintptr_t> m_tap_carried{};
    std::chrono::steady_clock::time_point m_tap_watch_until{};
    std::chrono::steady_clock::time_point m_tap_released{};
    std::atomic<std::uintptr_t> m_bonus_weapon{};
    std::chrono::steady_clock::time_point m_next_log{};
    std::string_view m_last_log_reason{};
    bool m_was_alive{};

    mutable std::mutex m_automation_mutex{};
    std::unordered_map<std::uintptr_t, dry_entry> m_dry{};
    std::deque<std::chrono::steady_clock::time_point> m_change_history{};
    std::uintptr_t m_last_active{};
    int m_engagement_changes{};
    bool m_change_stand_down{};
    bool m_pickup_pending{};
    std::chrono::steady_clock::time_point m_tap_activity_until{};
    std::chrono::steady_clock::time_point m_auto_switch_hold_until{};
};

// Auto Health Shot: the Auto Bonus Weapon pattern (a key held long enough for one game input sample, then released)
// applied to the player's health shot bind. Below the configured health and out of a fight (not aiming and not
// shooting), the bind is pressed until the syringe is in hand; the primary attack is then held for the injection and a
// firearm is drawn again. It is a standalone automation: it does not need the walk bot to be running.
class auto_health_shot_t
{
public:
    void tick();
    void reset();
    void on_render(render::draw::draw_list& draw_list);

private:
    enum class phase : std::uint8_t
    {
        idle,
        drawing,   // the health shot bind is being pressed; waiting for the syringe
        injecting, // the primary attack is held for the injection
        restoring, // a firearm is being drawn again
    };

    // Why the idle state is not starting a use; shown by the debug overlay.
    enum class block : std::uint8_t
    {
        none,
        disabled,
        no_key,
        dead,
        health_ok,
        auto_knife,
        auto_switch,
        recent_damage,
        player_near,
        aiming,
        autofire,
        attack_held,
        cooldown,
        no_syringe,
        no_firearm,
        input_blocked,
        not_running,
    };

    using owned_control = input_lifecycle::owned_control;

    [[nodiscard]] bool send_key(owned_control& control, std::uint16_t key, bool pressed);
    [[nodiscard]] bool send_attack(bool pressed);
    [[nodiscard]] bool release_all();
    // The aimbot/trigger currently holds a target, or autofire/attack is running. Reads the engagement timestamps the
    // aimbot publishes every active tick instead of the last selected target, which stays behind when its tick stops.
    [[nodiscard]] static block combat_block(std::chrono::steady_clock::time_point now);
    // Raises or lowers the Auto Bonus weapon-slot reservation for the current phase.
    void sync_auto_bonus_priority() noexcept;
    void publish_debug(block reason) noexcept;

    owned_control m_key{};
    owned_control m_slot{};
    owned_control m_attack{};
    phase m_phase{phase::idle};
    int m_attempts{};
    std::chrono::steady_clock::time_point m_key_started{};
    std::chrono::steady_clock::time_point m_slot_started{};
    std::chrono::steady_clock::time_point m_next_action{};
    std::chrono::steady_clock::time_point m_inject_at{};
    std::chrono::steady_clock::time_point m_injection_until{};
    std::chrono::steady_clock::time_point m_retry_at{};
    // Health-drop tracking: any decrease is damage taken, and the use waits out the configured window so it does not
    // start injecting in the middle of a fight that is still going on.
    int m_last_health{-1};
    std::chrono::steady_clock::time_point m_damage_at{};
    std::chrono::steady_clock::time_point m_damage_until{};
    // Distance to the nearest living enemy measured by the last gate check; negative when there was none.
    float m_near_distance{-1.0f};

    // Debug values the render thread reads.
    std::atomic<std::uint8_t> m_debug_phase{};
    std::atomic<std::uint8_t> m_debug_block{};
    std::atomic<std::int32_t> m_debug_health{};
    std::atomic<int> m_debug_attempts{};
    std::atomic<bool> m_debug_syringe{};
    std::atomic<bool> m_debug_attack{};
    std::atomic<bool> m_debug_key{};
    std::atomic<int> m_debug_near{};
    std::atomic<int> m_debug_next_ms{};
};

// Bunny Hop ported from Vesta (features/misc/bhop.cpp, Apache-2.0). Only the Bunny branch is kept: Edge Jump and its
// collision prediction are deliberately absent. The jump key is owned through the input gateway's key gate, and
// release() tears that ownership down on every exit path.
class bhop_t
{
public:
    void tick();
    // True while the movement worker has the activation gate established and the activation key is actually held.
    [[nodiscard]] bool active() const noexcept { return m_active.load(std::memory_order_acquire); }
    // Clears the key gate and the per-ground-sample state. When restore_physical_jump is true and the gate had swallowed
    // a physical jump press, the player's own jump is put back so leaving the feature does not eat a held key.
    void release(bool restore_physical_jump = false) noexcept;

private:
    void reset_sample() noexcept;

    int m_reported_jump_key{-1};
    std::uint16_t m_jump_key{};
    bool m_gate_requested{};
    float m_last_simulation_time{-1.0f};
    std::uintptr_t m_bunny_pawn{};
    std::chrono::steady_clock::time_point m_last_bunny_tap{};
    // Render-thread view of the activation gate; the movement worker is the only writer.
    std::atomic<bool> m_active{};
    // Round identity used to release input across a round or map change.
    std::uintptr_t m_rules_object{};
    int m_rules_rounds{};
    bool m_rules_known{};
    std::chrono::steady_clock::time_point m_next_rules_check{};
};

inline nade_helper_t& nade_helper()
{
    static nade_helper_t value{};
    return value;
}
inline auto_accept_t& auto_accept()
{
    static auto_accept_t value{};
    return value;
}
inline auto_crouch_t& auto_crouch()
{
    static auto_crouch_t value{};
    return value;
}
inline auto_bonus_t& auto_bonus()
{
    static auto_bonus_t value{};
    return value;
}
inline auto_health_shot_t& auto_health_shot()
{
    static auto_health_shot_t value{};
    return value;
}
inline bhop_t& bhop()
{
    static bhop_t value{};
    return value;
}
// Writes the live Auto Accept resolver report for a diagnostic run; 0 when the Panorama registry was readable.
int auto_accept_report(std::ostream& out, const game::attach_status& attached);

} // namespace features::misc
