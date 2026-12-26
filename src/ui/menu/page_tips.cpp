#include <stdafx.hpp>
#include <ui/menu/page_tips.hpp>

namespace ui::menu::tips
{
namespace
{
// Rows the Aimbot and Triggerbot pages share.
constexpr row_tip k_combat[]{
    {"", "Inherit Global Settings", "On, this weapon group uses the Global tab. Off, it gets its own values."},
    {"Master Switch", "Mode", "Hold works while the key is down, Toggle switches with each press, Always On needs no key."},
    {"", "Key", "The key that activates this feature."},
    {"", "Checks", "Stops this feature while you are in the air, while a flash blinds you, or when smoke is in the way."},
    {"", "Only Visible", "On, targets behind walls are ignored. Off, it may shoot through walls that let enough damage "
                         "through."},
    {"", "Min Damage", "The least damage a shot through a wall must do. Shots in the open are not limited by it."},
    {"", "Damage Override", "Swaps Min Damage for another value while its key is active, for example to allow weaker "
                            "wall shots."},
    {"Damage Override", "Mode", "Hold uses the other value while the key is down, Toggle switches with each press."},
    {"Damage Override", "Override Damage", "The value used instead of Min Damage while the override is active."},
};

constexpr row_tip k_aimbot[]{
    {"", "Master Switch", "Turns the aimbot on. It moves your aim onto an enemy inside the FOV; it does not shoot."},
    {"", "Hitboxes", "The body parts it may aim at."},
    {"", "Fight First",
     "Which enemy inside the FOV it aims at first: the one nearest the crosshair, with the least health, looking at you, "
     "or closest to you. It stays on its target unless another is clearly a better choice."},
    {"", "Lethal Only", "Aims at the body only when that shot would kill. The head is always allowed."},
    {"", "FOV", "How far from your crosshair an enemy may be for the aimbot to react."},
    {"FOV", "Mode", "Fixed is one size. Distance and Target make it larger up close and smaller far away."},
    {"FOV", "Radius", "The size in degrees. Smaller looks more natural."},
    {"FOV", "Max Radius", "The size against an enemy right in front of you."},
    {"FOV", "Visualization", "Draws the area on screen."},
    {"Advanced", "Full Size At", "Up to this distance the FOV has its largest size."},
    {"Advanced", "Max Radius", "The size against an enemy right in front of you."},
    {"Advanced", "Min Size At", "From this distance on the FOV has its smallest size."},
    {"Advanced", "Min Radius", "The size against far enemies."},
    {"Advanced", "Falloff", "How the size changes between the two distances. 1 is even."},
    {"", "Humanizer Profile", "Makes the aim move like a hand instead of in a straight line."},
    {"Humanizer Profile", "Amount", "How much of the human motion is added. 0 is purely mechanical."},
    {"Humanizer Profile", "Smoothing", "Higher moves onto the target more slowly."},
    {"Motion", "Wind", "Sideways drift while the aim travels."},
    {"Motion", "Max Step", "The largest turn in one movement. Lower limits fast flicks."},
    {"Behavior", "Reaction Min", "The shortest wait before the aim starts moving to a new target."},
    {"Behavior", "Reaction Max", "The longest wait before the aim starts moving. A random time between the two is used."},
    {"Behavior", "Curve", "How much the path bends on its way to the target."},
    {"Behavior", "Overshoot Chance", "How often the aim goes slightly past the target and comes back."},
    {"Behavior", "Overshoot Amount", "How far past the target an overshoot may go."},
    {"Behavior", "Jitter", "Small shakes while the aim is on the target."},
    {"Behavior", "Deadzone", "Stops correcting once the aim is this close to the target."},
    {"", "Multi-Point", "Aims at several points on each body part instead of only its center."},
    {"Multi-Point", "Performance", "How many points are checked. High Performance checks the fewest, Low the most."},
    {"Multi-Point", "Cap Points", "Adds points at the ends of each body part."},
    {"Multi-Point", "Side Points", "Adds points at the sides of each body part."},
    {"Multi-Point", "Display Multipoints", "Draws the points on the target."},
    {"Multi-Point", "Head Scale", "How far from the center of the head its points spread."},
    {"Multi-Point", "Body Scale", "How far from the center of the body its points spread."},
    {"Multi-Point", "Limbs Scale", "How far from the center of arms and legs their points spread."},
    {"", "Prediction", "Aims ahead of a moving enemy to make up for the delay of the aim itself."},
    {"Prediction", "Max Horizon", "The furthest ahead it may aim, in time. Lower is safer against sudden stops."},
    {"Prediction", "Acceleration", "Also uses how the enemy speeds up or slows down. Quicker to react, less steady."},
    {"", "RCS", "Recoil control: pulls the aim against the recoil while you spray."},
    {"RCS", "Start Bullet", "The shot in a spray from which the recoil is corrected."},
    {"RCS", "Pitch Strength", "How much of the upward recoil is corrected. 100% cancels it."},
    {"RCS", "Yaw Strength", "How much of the sideways recoil is corrected. 100% cancels it."},
    {"RCS", "Correction Time", "How long a correction takes. Higher is smoother but follows the recoil later."},
};

constexpr row_tip k_triggerbot[]{
    {"", "Master Switch", "Shoots for you when your crosshair is on an enemy. It does not move your aim."},
    {"", "Hitboxes", "The body parts that make it shoot."},
    {"", "Seed Type", "None shoots by hit chance. The others work out the spread of the next bullet and shoot only when "
                      "it hits: Restricted needs your crosshair on the enemy, Unrestricted does not."},
    {"", "Reaction Time (ms)", "How long to wait before the shot."},
    {"", "Hitchance", "Shoots only when the shot is at least this likely to hit. Higher shoots less often."},
    {"", "Auto Stop", "Stops your movement for the shot, so it is accurate."},
    {"Auto Stop", "Stop Speed", "You have to be at least this slow before it shoots."},
    {"Auto Stop", "Shoot Speed", "The same limit as a share of the weapon's top speed. The lower of the two counts."},
    {"", "Shot Timing", "Delays before and after a shot, so shots do not come at machine speed."},
    {"Shot Timing", "Delay Before", "The wait between seeing the enemy in the crosshair and shooting."},
    {"Shot Timing", "Randomize", "Makes the wait longer or shorter by up to this much each time."},
    {"Shot Timing", "Outlier Chance", "How often a shot gets the extra delay below, like a slow reaction."},
    {"Shot Timing", "Outlier Delay", "The extra delay of such a slow shot."},
    {"Shot Timing", "Delay After", "The pause after a shot before the next one."},
    {"", "Predictive", "Takes movement during the shot delay into account."},
    {"", "Lethal Only", "Shoots at the body only when that shot would kill. The head is always allowed."},
    {"", "Show Decision Debug", "Shows on screen why the triggerbot is or is not shooting."},
};

constexpr row_tip k_visuals[]{
    // Players
    {"", "Enable Player ESP", "Draws information on enemies, also through walls. The rows below choose what is drawn."},
    {"", "Legit Sync", "Shows an enemy only when you could know about them: seen, on the radar or heard."},
    {"Legit Sync", "Hide When Spectated", "Hides the visuals while somebody is spectating you."},
    {"Legit Sync", "Direct Visibility", "Shows enemies you can see."},
    {"Legit Sync", "Radar Spotted", "Shows enemies that are spotted on the radar."},
    {"Legit Sync", "Audible Sounds", "Shows enemies that make a sound near you."},
    {"Legit Sync", "Radar Hold", "How long an enemy stays shown after being spotted on the radar."},
    {"Legit Sync", "Hearing Distance", "How close an enemy has to be for a sound to count."},
    {"Legit Sync", "Pulse Minimum", "Enemies you do not see directly fade in and out. This is the faintest point."},
    {"Legit Sync", "Pulse Maximum", "Enemies you do not see directly fade in and out. This is the strongest point."},
    {"Legit Sync", "Pulse Period", "How long one fade in and out takes."},
    {"", "Background Fill", "Fills the box. Its settings also hold the box colors."},
    {"", "Info Flags", "Short labels next to a player, such as money, zoomed in or defusing."},
    {"Info Flags", "Active Flags", "Which labels are shown."},
    {"Info Flags", "Edit Flag", "The label the rows below change."},
    {"Ammo Indicator", "Exact Ammo Count", "Shows the number of bullets as well."},
    {"", "Chams", "Colors the player models. The two rows below set the look for seen and hidden parts."},
    {"", "Chams Visible", "The look of the parts you can see."},
    {"", "Chams Occluded", "The look of the parts behind walls."},
    {"Chams", "Antialiasing", "Smooths the edges of the models."},
    {"Chams", "Model Glow", "A soft glow around the models."},
    {"Chams", "Death Shatter", "Breaks a killed enemy into particles."},
    {"Chams", "On Hit Chams", "Leaves a copy of the enemy where your shot hit."},
    {"Chams", "Occlusion", "What else counts as cover besides walls."},
    {"Occlusion", "Dynamic Doors", "Doors hide the parts behind them."},
    {"Occlusion", "Smoke Occlusion", "Smoke hides the parts behind it."},
    {"", "Show View Line", "A line in the direction the enemy is looking."},
    {"", "Offscreen Arrows", "Arrows around your crosshair that point to enemies outside your view."},
    {"Offscreen Arrows", "Arrow Radius", "How far from the center of the screen the arrows are."},
    {"", "Threat Hitboxes", "Draws the head and body hitboxes on the enemy."},
    {"", "Sound ESP", "Draws a ring where an enemy made a sound."},
    {"Sound ESP", "Local Sync", "Only sounds you could hear yourself."},
    // Items, projectiles, bomb
    {"", "Enable Item ESP", "Shows weapons and equipment lying on the ground."},
    {"", "Max Distance", "Items further away than this, in meters, are not shown."},
    {"", "Enable Projectiles", "Shows grenades in flight and their effects on the ground."},
    {"", "Display Mode", "Indicator draws an icon with a ring, Text Only draws just text."},
    {"", "Effect Timer", "How long the smoke, fire or decoy still lasts."},
    {"", "Effect Timer Ring", "A ring that shows how long the smoke, fire or decoy still lasts."},
    {"", "Inferno Bounds", "Outlines the area that is burning."},
    {"", "Enable Bomb ESP", "Shows where the bomb is, before and after the plant."},
    {"", "Bomb Info Panel", "A panel with the time left and the defuse state after the plant."},
    {"", "Safe Zone Contour", "Lines on the ground that show where you survive the explosion."},
    {"Safe Zone Contour", "Gradient Bands", "How many lines are drawn."},
    {"Safe Zone Contour", "Band Step", "The difference in damage between two lines."},
    {"Safe Zone Contour", "Render Radius", "How far around you the lines are drawn."},
    // Radar
    {"", "Overlay Enemy Markers", "Draws enemies on top of the game's own radar."},
    {"", "Grenade Markers", "Shows grenades on the radar."},
    {"", "Grenade Trajectories", "Shows the path of thrown grenades on the radar."},
    {"", "Grenade Zones", "Shows the area of smokes and fires on the radar."},
    // Effects
    {"", "Enable Bullet Tracers", "Draws the path of your shots."},
    {"Enable Bullet Tracers", "Impact Cubes", "Marks where the bullets hit."},
    {"Lifetime", "Max Tracers", "The oldest line disappears when there are more than this."},
    {"", "World Hitmarker", "A cross at the spot where you hit an enemy."},
    {"", "Hit Sound", "Plays a sound when you hit an enemy."},
    {"Hit Sound", "Floating Damage", "Shows the damage as a number that rises from the hit."},
    {"", "Enable Visual No Flash", "While you are flashed, draws the map and players over the white screen."},
    {"Enable Visual No Flash", "Style", "Shaded draws surfaces, Lines only the edges."},
    {"Enable Visual No Flash", "Render Distance", "How far the map is drawn. Lower costs less performance."},
    {"", "Enable Visual No Smoke", "Draws the map behind smoke, so you can see through it."},
    {"Enable Visual No Smoke", "Style", "Shaded draws surfaces, Lines only the edges."},
    {"Enable Visual No Smoke", "Render Distance", "How far the map is drawn. Lower costs less performance."},
    // Crosshair
    {"", "Enable Crosshair", "Draws an extra crosshair in the middle of the screen."},
    {"Draw Lines", "T-Style", "Leaves out the upper line."},
    {"", "Penetration Indicator", "Colors the crosshair by whether a shot goes through the wall you aim at."},
    {"Penetration Indicator", "Min Damage", "The least damage behind the wall that still counts as going through."},
};

constexpr row_tip k_misc[]{
    // General
    {"", "Reset Game Binds", "Sets all binds on this page back to the game's defaults."},
    {"", "Diagnostic Report", "Saves a report to your desktop that you can attach when you report a problem."},
    {"", "Logs", "Opens the folder with PASTA's log files."},
    {"", "First-run Guide", "Shows the introduction again."},
    {"", "Unload PASTA", "Closes PASTA. The game keeps running."},
    // Overlay
    {"", "Menu Size", "The size of this menu and the overlay panels."},
    {"", "FPS Limiter", "Limits how often the overlay is drawn. It does not limit the game."},
    {"", "GPU Effects", "Needed for chams, glow, No Flash and No Smoke. Off saves performance."},
    {"", "CPU Priority", "Who goes first when the processor is busy."},
    {"", "GPU Priority", "Who goes first when the graphics card is busy."},
    {"", "OBS Bypass", "Hides the overlay from screenshots, recordings and streams. While this menu is open, everything "
                       "is visible to them."},
    {"", "Show Watermark", "The bar with FPS, ping and other values. FPS is the frame rate of the game."},
    {"Show Watermark", "Show Profile", "Your Windows name and picture at the end of the bar. Other"
                                       "s can see it in your screenshots and streams."},
    {"", "Show Spectators", "A list of the players who are watching you."},
    {"", "Show Event Log", "Short messages about your shots, hits and kills."},
    {"Show Event Log", "Position", "The corner of the screen the messages appear in."},
    {"Show Event Log", "Events", "Which messages appear."},
    {"", "Show Active Binds", "A list of the features that are active right now."},
    {"Show Active Binds", "Always On Binds", "Lists features that need no key."},
    {"Show Active Binds", "Hold Binds", "Lists features that work while a key is held."},
    {"Show Active Binds", "Toggle Binds", "Lists features a key switches on and off."},
    {"", "Show Bomb Info", "A panel with the time left and the defuse state after the plant. Needs Enable Bomb ESP on the Visuals page."},
    // Movement
    {"", "Enable Bunny Hop", "Jumps again the moment you land while the key is held. Paused while the Walk Bot is on."},
    // Grenades
    {"", "Lineup Helper", "Shows where to stand and where to aim for saved grenade throws on this map."},
    {"Geometry", "Draw Distance", "Throws further away than this are not shown."},
    {"Geometry", "Marker Distance", "How close you have to be for the details of a throw to appear."},
    {"Geometry", "Stand Radius", "The size of the circle you have to stand in."},
    {"Geometry", "Release Radius", "How exactly you have to stand on the spot before aim assist may throw."},
    {"Geometry", "Height Tolerance", "How much higher or lower than the spot you may stand."},
    {"", "Lineup Aim Assist", "Turns your aim to the throw while its key is held."},
    {"Lineup Aim Assist", "Auto Release", "Also throws the grenade once you stand and aim correctly."},
    {"Aim Tuning", "Smoothing", "Higher turns to the throw more slowly."},
    {"Aim Tuning", "Lock Threshold", "How close to the exact angle the aim has to be before the throw."},
    {"Aim Tuning", "Settle Time", "How long the aim has to stay there before the throw."},
    {"", "Trajectory Preview", "Draws the path a grenade will take and where it ends."},
    {"Trajectory Preview", "Local Prediction Only", "Leaves out the grenades other players throw."},
};
} // namespace

std::vector<const char*> all_texts()
{
    std::vector<const char*> result{k_automation_locked_tip, k_walk_bot_off, k_items_off,
                                    k_projectiles_off,       k_bomb_off,     k_crosshair_off};
    for (const auto tips : {std::span<const row_tip>{k_combat}, std::span<const row_tip>{k_aimbot},
                            std::span<const row_tip>{k_triggerbot}, std::span<const row_tip>{k_visuals},
                            std::span<const row_tip>{k_misc}, walk_bot_tips(), automation_tips()})
        for (const auto& tip : tips)
        {
            result.push_back(tip.label.data());
            result.push_back(tip.text);
        }
    return result;
}

const char* find(const std::span<const row_tip> tips, const std::span<const std::string_view> panels,
                 const std::string_view label)
{
    const auto match = [&](const std::string_view panel) -> const char*
    {
        const auto found = std::ranges::find_if(tips, [&](const row_tip& tip)
                                                { return tip.panel == panel && tip.label == label; });
        return found == tips.end() ? nullptr : found->text;
    };
    for (const auto panel : panels)
        if (const auto* text = match(panel))
            return text;
    return match({});
}

const char* aimbot(const std::span<const std::string_view> panels, const char* label)
{
    const auto* text = find(k_aimbot, panels, label);
    return text != nullptr ? text : find(k_combat, panels, label);
}

const char* triggerbot(const std::span<const std::string_view> panels, const char* label)
{
    const auto* text = find(k_triggerbot, panels, label);
    return text != nullptr ? text : find(k_combat, panels, label);
}

const char* visuals(const std::span<const std::string_view> panels, const char* label)
{
    return find(k_visuals, panels, label);
}

const char* misc(const std::span<const std::string_view> panels, const char* label)
{
    return find(k_misc, panels, label);
}
} // namespace ui::menu::tips
