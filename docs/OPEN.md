# Open points

What is undecided or not yet tried in the game. See "Remember what is going on" in `AGENTS.md`.

## To decide

Walk bot review of 2026-12-25: found by reading the code, nothing changed yet. The user picks what gets done.

1. Knife chase: once locked (110 units) it skips the wall, height, sight and other-enemy checks up to 1.35 x Distance
   (`combat()`, `committed`).
2. Evading a spawn-protected enemy: no floor check, and not held back during a jump or climb (`tick()`, `kind::evade`).
3. Hunting: stuck inside one mesh area bans nothing, and `plan_hunt()` plans the same way to the same enemy again.
4. A door 110 to 220 units ahead switches the stuck watch off while nothing deals with the door (`watch_progress()`).
5. Hidden enemies: the watched spot is limited to 8 degrees up and 10 down (`look()`, `gaze::mode::check`).
6. Hit reaction turns to the nearest enemy with a clear line, not to the one that shot.
7. A fight has no way out when no shot comes, and it also stops the bot on a ladder.
8. A failed read of the spawn time (0) counts as a new match and resets everything.

Ideas: fall back when hurt, session report, plant and defuse.

Product review of 2026-12-25, nothing changed yet:

- Auto Accept only clicks while the game is in front, and says nothing when a match is found while it is not.

## To try in the game

- Avoid Fire: stepping out of a molotov, also while shooting (Auto Stop now yields) and in a knife chase; a molotov on
  the route, one with no way round, and one under the feet during a fight. The distances
  (`k_fire_reach`, `k_fire_clear`) are estimates.
- Frame rate with the walk bot on, now that `build/bin/pasta.exe` is an optimised build: it was 50 to 80, against 240 with
  the bot off.
- Own Aim with Head off (chest shots, none at the neck), and whether Hand Speed and Smoothing are easy to tell apart now
  that the Aimbot tab pauses.
- Prefer Body Aim and Avoid One Taps, alone and together, and with an enemy that shows only its head.
- FPS in the watermark next to the game's own counter, also after a map change.
- Soft Spray (also with a Burst Length) and Relaxed Walking (also its pauses), each alone and with Rage. The
  speeds and pauses are estimates (`walk_bot_view.cpp`, `aimbot.cpp`).
- The walk bot with every visual turned off.

## Settled

- The menu's bottom bar keeps showing the Windows name and picture for everyone. Do not suggest hiding them again.
