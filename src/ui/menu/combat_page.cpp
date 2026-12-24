#include <stdafx.hpp>
#include <ui/menu/internal.hpp>
#include <ui/menu/combat_widgets.hpp>

namespace ui
{
using namespace ui::menu::detail;
using namespace ui::menu::combat;

void menu_t::begin_combat_page(bool triggerbot)
{
    static constexpr const char* groups[]{"Global", "Pistol", "SMG", "Rifle", "Shotgun", "Sniper", "Heavy"};
    ImGui::SetCursorPos({14.0f, 8.0f});
    for (int i = 0; i < 7; ++i)
    {
        if (i)
            ImGui::SameLine(0.0f, 8.0f);
        // The dot marks the groups that no longer follow Global, so an override is visible without opening every tab.
        const auto overridden = i > 0 && !config::combat_settings.overrides[i - 1].use_global;
        if (tab_button(groups[i], m_weapon_group == i - 1, overridden) && m_weapon_group != i - 1)
        {
            m_weapon_group = i - 1;
            reset_subtab_animation();
        }
    }

    ImGui::SetCursorPos({14.0f, 44.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::BeginChild(triggerbot ? "##trigger_cards" : "##aim_cards", {772.0f, 536.0f}, false);
    begin_cards(triggerbot ? "##trigger_grid" : "##aim_grid");
}

void menu_t::end_combat_page()
{
    end_cards();
    ImGui::EndChild();
    ImGui::PopStyleVar();
}
} // namespace ui
