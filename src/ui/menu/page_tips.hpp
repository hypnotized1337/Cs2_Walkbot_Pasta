#pragma once
#include <span>
#include <string_view>

// Row tooltips of the settings pages: what a setting does, for the rows whose label does not already say it. Plain
// colour, size and thickness rows have none on purpose.
namespace ui::menu::tips
{
// `panel` is the settings popup the row sits in, empty for a row on a card. It is needed because a label alone is
// ambiguous: "Distance" is a rear-defense radius in one popup and a knife reach in another.
struct row_tip
{
    std::string_view panel;
    std::string_view label;
    const char* text;
};

// Innermost popup first: a popup without an entry of its own falls back to the popup that opened it, then to the card.
[[nodiscard]] const char* find(std::span<const row_tip> tips, std::span<const std::string_view> panels,
                               std::string_view label);

// Lookups for row_tip_scope, one per page.
[[nodiscard]] const char* aimbot(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* triggerbot(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* visuals(std::span<const std::string_view> panels, const char* label);
[[nodiscard]] const char* misc(std::span<const std::string_view> panels, const char* label);
} // namespace ui::menu::tips
