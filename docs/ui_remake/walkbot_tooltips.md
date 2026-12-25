# Walk Bot tooltips

The texts the Walk Bot page shows on a long hover (800 ms, `k_row_tip_delay` in `src/ui/menu/layout.cpp`). They come
from the single table `k_walk_tips` in `src/ui/menu/walk_bot_page.cpp`; change the table, not this list, and a row
with no entry there has no tooltip.

Rows inside a settings popup are qualified by that popup (the Panel column), because a label alone is ambiguous:
"Distance" is a rear-defense radius on one card and a knife reach on another. Lookup tries the innermost popup first,
then the ones around it, then the bare label.

| Panel | Row | Tooltip |
| --- | --- | --- |
| (card row) | Enable Walk Bot | Turns the bot on. Off, it sends no input and the automation card below is disabled; its saved switches come back when this is turned on again. |
| (card row) | Preset | How the bot fights. Legit is calm, Medium is balanced, Rage is as fast as it gets. Changing one of those settings yourself shows Custom. |
| (card row) | Routes | Where the route comes from: random nav-mesh points, or the routes you recorded on this map and side. |
| (card row) | Behaviour | How it moves and what it does on the way: hunting a seen enemy, turning the view, and breaking what is in the way. |
| Behaviour | Hunt Enemies | Heads for a known enemy instead of the route, and back to the route source once there is none. |
| Behaviour | Turn Camera | Turns the view along the route. Aim, the trigger, the menu and your own mouse always win over this. |
| Behaviour | Break Obstacles | Attacks vents, boards and glass that block the way. Doors are opened whether this is on or off. |
| (card row) | Own Aim | The bot's own hand: a quick smooth turn onto the chosen hitboxes, then tracking. Its trigger is Autofire below. |
| Own Aim | Hand Speed | How fast the hand turns: 1 is a quick player, 2 a very fast one. |
| Own Aim | Smoothing | Extra ease on the fight hand on top of its speed: 0 is mechanical, 100 is calm. |
| Own Aim | Jitter | Micro movement added to the hand while it tracks, in degrees. |
| Own Aim | Reaction Time (ms) | How long a newly seen enemy has to stay in sight before the fight starts. |
| Own Aim | Body If Lethal | Takes a chest shot instead of the head when the chest shot would already kill. |
| Own Aim | Hitboxes | The hitboxes this hand may aim at: head, body, arms and legs, in any combination. |
| Own Aim | Multi-Point | Aims at several points per hitbox — the centre plus capsule ends and lateral points — instead of one centre. |
| Multi-Point | Performance | How many candidate points the geometry offers. High Performance is the cheapest per tick, Low the slowest. |
| Multi-Point | Cap Points | Adds the ends of the hitbox capsule as aim points. |
| Multi-Point | Side Points | Adds points to the sides of the hitbox capsule. |
| Multi-Point | Display Multipoints | Draws the computed points on the target. |
| Multi-Point | Head Scale | How far out from the head centre its points spread. |
| Multi-Point | Body Scale | How far out from the chest centre its points spread. |
| Multi-Point | Limbs Scale | How far out from the limb centres their points spread. |
| (card row) | Target Prediction | Aims Own Aim at where a moving enemy will be when the view gets there, and moves the hand along with it. |
| Target Prediction | Max Lead (ms) | The furthest ahead it may aim. It uses only the time the hand still needs to get there. Lower is safer against sudden stops. |
| Target Prediction | Show Prediction | Draws where every enemy will be, Max Lead ahead, and how far the guess misses. Always on, also with the Walk Bot off. |
| Show Prediction | Style | The predicted body as a skeleton or as a box around it. |
| Show Prediction | Color | Color of the predicted body and its label. |
| (card row) | Autofire (Triggerbot Settings) | Fires when the bot's own aim is on a target, using the Triggerbot tab's settings. |
| (card row) | Spray Mode | Holds the trigger on SMGs, rifles and machine guns instead of one press per shot. |
| Spray Mode | Settle Before First Shot (ms) | The lock has to stay inside the start error for this long, so the first bullet leaves on a settled crosshair. |
| Spray Mode | Start Error | Aim error in degrees the lock must come inside before the spray may start. |
| Spray Mode | Keep Error | Aim error the lock may drift to while spraying; past it the spray releases. |
| Spray Mode | Spray Log (CSV) | Writes one CSV row per spray tick to Documents\PASTA\logs. A debug aid. |
| (card row) | Rear Defense | Turns at once onto an enemy in the cone behind you, with its own aim settings and weapon. |
| Rear Defense | Distance | How far behind you the cone reaches, in game units. |
| Rear Defense | Rear FOV | Full width of the cone, centred on the back of the view. |
| Rear Defense | Smoothing | How the rear hand turns: 0 snaps, 100 turns like the normal fight hand. |
| Rear Defense | Hitboxes | The hitboxes the rear hand may aim at. |
| Rear Defense | Weapon | What it engages with: the firearm in hand or the knife slot. |
| (card row) | React To Hits | When a hit lands from an enemy out of view, turns quickly toward the likely shooter — the nearest enemy that can see you — and fights once it is in view. |
| (card row) | Remember Hidden Enemies | Stands and aims at the spot where the enemy it was fighting went out of sight. Off, it walks on. |
| Remember Hidden Enemies | Remember For (ms) | How long it watches the spot. |
| (card row) | React To Flashes | Fully blinded, it stops aiming and shooting and steps back until it can see again. |
| (card row) | Show Route | Draws the route the bot is walking. |
| Show Route | Route Color | The route line's colour. |
| Show Route | Route Thickness | The route line's width in pixels. |
| (card row) | Show Nav Mesh | Draws the nav mesh around you. |
| Show Nav Mesh | Mesh Color | The nav mesh line colour. |
| Show Nav Mesh | Mesh Distance | How far from you the nav mesh is drawn, in game units. |
| (card row) | Recorded Routes | Draws the routes recorded on this map and side. Recording itself is the Record Route Key. |
| Recorded Routes | Record Route Key | Press it to start recording a route, walk it yourself, press it again to stop. Kept per map and side. |
| Recorded Routes | Folder | Opens the folder the recorded routes are stored in. |
| (card row) | Auto Crouch | Holds the game's duck bind while the aimbot is on a living target; lifts it when that target dies or breaks the sight line. |
| (card row) | Auto Scope | Scopes sniper rifles while the bot's own aim fights; after a kill it leaves the scope and draws the primary for the next target. |
| (card row) | Auto Bonus Weapon | Taps the pickup key on a timer to grab bonus weapons. Pauses while Auto Knife, Auto Health Shot or Auto Weapon Switch is acting, and won't re-pick an empty bonus weapon. |
| Auto Bonus Weapon | Pickup Key | The game bind that picks a weapon up. |
| Auto Bonus Weapon | Interval | How often the pickup key is tapped, in milliseconds. |
| (card row) | Auto Knife | Finishes an enemy inside knife range with slot 3 and a secondary attack instead of the gun. |
| Auto Knife | Distance | The range in game units that counts as knife range. |
| Auto Knife | Respawn Grace (ms) | A respawned enemy cannot be knifed until this much time has passed since its spawn. |
| Auto Knife | Knife Only When Target Is AFK | Only knives an enemy that is standing still, so the bot does not chase an active player. |
| Auto Knife | Show Eligibility Debug | Draws each enemy's knife anchor, spawn, moved flag and eligibility. |
| (card row) | Auto Health Shot | Below the health threshold, after a pause in damage and with no enemy close, draws the health shot, injects and draws a firearm again. Works without the Walk Bot. |
| Auto Health Shot | Health Below | Uses the health shot below this health. |
| Auto Health Shot | No Damage For | Waits this long after the last damage before using the health shot. |
| Auto Health Shot | No Enemy Within | Never starts a use while a living enemy is this close. 0 turns the check off. |
| Auto Health Shot | Use Bind | The game bind that draws the health shot (X by default). |
| Auto Health Shot | Show Debug | Draws the Auto Health Shot state on screen. |
| (card row) | Auto Weapon Switch | Swaps to a loaded weapon when the one in hand is empty, then swaps back after the switch-back time — held back while a fight is on. |
| Auto Weapon Switch | Switch Delay | Waits this long after the weapon runs dry before switching. |
| Auto Weapon Switch | Switch Back | Goes back to the primary this long after the switch, once no enemy is in sight. 0 never goes back. |
| Auto Weapon Switch | Primary Slot | The key that selects the primary firearm, sent to the game. |
| Auto Weapon Switch | Pistol Slot | The key that selects the pistol, sent to the game. |
| Auto Weapon Switch | Debug Log | Writes the Auto Weapon Switch decisions to the log. |
| (card row) | Auto Reload | Reloads under half a magazine, but only when no enemy can get a line of fire during the reload. |
| (card row) | Auto Pistol | Autofire shoots semi-automatic pistols as fast as they stay accurate. The same switch as on the Automation page. |
| (card row) | Auto Buy | Buy-menu codes bought on spawn: each item has a code, a side and a money condition. |
| Auto Buy | Preset | The preset being edited: the default one, or one per game mode. |
| Auto Buy | Own Preset | Uses this mode's preset instead of the default one. |
| Auto Buy | One Random Item | Buys one of the items that apply, at random, instead of all of them. |
| Auto Buy | Enabled | This item is bought. |
| Auto Buy | Buy Code | The digits pressed in the buy menu for this item. |
| Auto Buy | Side | Which side buys this item. |
| Auto Buy | Money | When the item is bought: always, below the amount, or at least the amount. |
| Auto Buy | Amount | The money the money rule compares against. |
| Auto Buy | Remove Item | Removes this item from the preset. |
| Auto Buy | Add Item | Adds an empty item to the preset, up to ten. |

## Locked automation card

While **Enable Walk Bot** is off, the whole WALK BOT AUTOMATION card is disabled and every one of its rows shows the
same sentence, immediately rather than after the hover delay:

> Enable Walkbot to use these features

## Not described

- The **Auto Buy** item rows ("Item 2400 T < $2000"). Their title is built from the item's own code, side and money
  rule, so it has no stable label to key a text on; the row already spells out all three.
- The **Route** list, the **Refresh** / **Open** buttons and the entries inside a preset dropdown, which are list
  entries rather than plugin controls.
