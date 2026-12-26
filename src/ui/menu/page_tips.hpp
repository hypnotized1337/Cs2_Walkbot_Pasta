#pragma once
#include <span>
#include <string_view>
#include <vector>

// Row tooltips of the settings pages: what a setting does, for the rows whose label does not already say it. Plain
// colour, size and thickness rows have none on purpose.
namespace ui::menu::tips
{
// `panel` is the settings popup the row sits in, empty for a row on a card. It is needed because a label alone is
// ambiguous: "Distance" is a knife reach in one popup and an ESP range in another.
struct row_tip
{
    std::string_view panel;
    std::string_view label;
    const char* text;
};

// Shown instead of a row's own text while the switch it depends on is off.
inline constexpr const char* k_automation_locked_tip = "Enable Walkbot to use these features";
inline constexpr const char* k_walk_bot_off = "This is part of the Walk Bot. Turn on Enable Walk Bot to use it.";
inline constexpr const char* k_items_off = "Turn on Enable Item ESP to use this.";
inline constexpr const char* k_projectiles_off = "Turn on Enable Projectiles to use this.";
inline constexpr const char* k_bomb_off = "Turn on Enable Bomb ESP to use this.";
inline constexpr const char* k_crosshair_off = "Turn on Enable Crosshair to use this.";

// Innermost popup first: a popup without an entry of its own falls back to the popup that opened it, then to the card.
[[nodiscard]] const char* find(std::span<const row_tip> tips, std::span<const std::string_view> panels,
                               std::string_view label);

// Lookups for row_tip_scope, one per page.
[[nodiscard]] const char* aimbot(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* triggerbot(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* visuals(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* misc(std::span<const std::string_view> panels, const char* label);

// The tables that live next to their pages.
[[nodiscard]] std::span<const row_tip> walk_bot_tips();
[[nodiscard]] std::span<const row_tip> automation_tips();

// Every label and text a tooltip can show, for the check that all of them are translated.
[[nodiscard]] std::vector<const char*> all_texts();
} // namespace ui::menu::tips
