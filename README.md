# PASTA

PASTA is a free, open-source assist for Counter-Strike 2 on Windows. It has an aimbot, a triggerbot, player ESP, grenade
lineups, and a Walk Bot that can move and fight on its own.

It runs as a separate program next to the game. It reads the game's memory without changing it, draws on a transparent
window on top, and controls the game with normal mouse and keyboard input. It does not inject code into the game or
install a driver.

> [!WARNING]
> Using this can get your account banned. No setting makes it safe from VAC, VAC Live, cooldowns or bans. Use it at your
> own risk.

**[Download the latest version](https://github.com/hypnotized1337/Cs2_Walkbot_Pasta/releases/latest)**

![The Visuals page next to the ESP editor](docs/images/page-visuals.png)

## Contents

- [Getting started](#getting-started)
- [The loader](#the-loader)
- [Features](#features)
- [Overlay panels](#overlay-panels)
- [Using the menu](#using-the-menu)
- [Configs and files](#configs-and-files)
- [Lua scripts](#lua-scripts)
- [Common problems](#common-problems)
- [Building from source](#building-from-source)
- [Credits and license](#credits-and-license)

## Getting started

You need 64-bit Windows 10 or 11 and Counter-Strike 2.

1. Download `pasta_loader.exe` from the [latest release](https://github.com/hypnotized1337/Cs2_Walkbot_Pasta/releases/latest).
2. Open it and accept the administrator prompt. It downloads PASTA for you.
3. Press **Load PASTA**. If Counter-Strike 2 is not running, the loader starts it.
4. In the game, press **Insert** to open the menu. Press **End** to close PASTA.
5. Not sure what a setting does? Rest the mouse on it for a moment and an explanation appears.

The first time PASTA runs, a short guide lets you choose the language and change these two keys.

Without the loader: download `pasta.exe` from the same page, start Counter-Strike 2, then run it.

## The loader

The loader installs PASTA, keeps it up to date and starts it.

| | |
| --- | --- |
| ![Loader home screen](docs/images/loader-start.png) | ![Loader downloading an update](docs/images/loader-download.png) |
| **Home.** Shows whether PASTA is up to date, and what is new after an update. Click **What's new** for the release page. | **Updates.** Checks GitHub when it opens and downloads a newer version, with the speed and the time left. |
| ![Loader launch steps](docs/images/loader-steps.png) | ![Loader finished](docs/images/loader-done.png) |
| **Launching.** Starts Steam and the game, waits until it has loaded, then starts PASTA. Every step shows how long it took. | **Ready.** PASTA is running. The loader closes by itself after five seconds, unless you press **Keep open**. |

- PASTA is installed in `Documents\PASTA`.
- If GitHub cannot be reached, the loader starts the version you already have.
- If something fails, it tells you what went wrong and lets you try again.
- You can drag the window from anywhere that is not a button. **Esc** cancels and closes it.
- It asks for administrator rights so it can detect the game when Steam runs as administrator. Steam and PASTA are
  started with normal rights, unless Steam or the game already runs as administrator.
- It updates itself as well as PASTA, then reopens on its own. Loaders up to 2.1.3 cannot do this: replace those by hand
  once.
- Every download is checked against the SHA-256 checksum GitHub publishes. A file that does not match is not installed.

## Features

### Aimbot

Moves your aim onto an enemy while a key is held, after a key press, or all the time.

- Choose which body parts to aim at and how close to the crosshair an enemy must be.
- With several enemies in reach, **Fight First** picks one: nearest to the crosshair, lowest health, looking at you, or
  closest.
- The humanizer controls how natural the movement looks: speed, curve, reaction time and small errors.
- Recoil control pulls the aim down as you spray.
- It can shoot through walls when the damage is above a minimum you set.
- It can hold back while you are jumping or flashed, or when smoke is in the way.
- Pistols, SMGs, rifles, shotguns, snipers and heavy weapons can each have their own settings.

| | |
| --- | --- |
| ![Aimbot page](docs/images/page-aimbot.png) | ![Humanizer settings](docs/images/page-aimbot-settings.png) |

### Triggerbot

Fires for you when your crosshair is on an enemy.

- Set the delay, the body parts, and how likely the shot must be to hit.
- Auto Stop stops your movement before the shot so it is accurate.
- It can fire only when the shot would kill, and it can shoot through walls.
- Settings can be different for each weapon type.

![Triggerbot page](docs/images/page-triggerbot.png)

### Visuals

Shows information that the game hides. The picture at the top of this page is the Visuals page. The ESP editor beside it
shows a live preview, where you can drag each part to where you want it.

| Tab | What it shows |
| --- | --- |
| Players | Box, name, weapon, health, armor, skeleton, view direction, colored models, arrows to enemies off screen, and rings where a sound was made. |
| Items | Weapons, grenades and other equipment on the ground. |
| Projectiles | Grenades in the air, how long they last, and the area a fire covers. |
| Bomb | Who carries it, where it is planted, the time left, the damage you would take, and the safe area. |
| Radar | Enemies, their details and grenades on the game's radar. |
| Effects | Bullet lines, bullet impacts, hit markers, hit sounds, damage numbers, and weaker flash and smoke effects. |
| Crosshair | Your own crosshair, which can also show whether a wall can be shot through. |

**Legit Sync** limits player ESP to enemies you could already know about: ones you can see, ones on the radar, or ones you
can hear.

### Walk Bot

Plays for you. It walks around the map, finds enemies and fights them.

- **Presets:** Legit is the calmest, Medium is balanced, and Rage is the fastest. You can change any setting afterwards.
- **Routes:** it picks random points on the map, or follows routes that you recorded by walking them yourself.
- **On the way:** it opens doors, breaks vents and glass, and can hunt enemies it knows about.
- **In a fight:** it has its own aim, can spray, and reacts when it is hit. You choose which enemy it fights first.
- **Fewer headshots:** Prefer Body Aim goes for the body, and Avoid One Taps leaves the head alone until the enemy is down
  to half health. The Legit preset turns both on.
- **Calmer play (off at first):** Relaxed Walking looks around more slowly and pauses now and then. Soft Spray softens the
  recoil control and can shoot in bursts.
- **Staying alive (off at first):** it can watch the spot where an enemy hid, stop fighting while blinded, and
  walk around fire.
- **Target prediction:** aims at where a moving enemy is about to be, up to 100 ms ahead. It can also draw that position
  for every enemy, even while the Walk Bot is off.

![Walk Bot page](docs/images/page-walkbot.png)

The same page has smaller helpers. Turn the Walk Bot on to change them.

| Helper | What it does |
| --- | --- |
| Auto Crouch | Crouches while the aim is on an enemy. |
| Auto Scope | Uses the scope on sniper rifles. |
| Auto Bonus Weapon | Picks up bonus weapons in Deathmatch. |
| Auto Knife | Uses the knife on enemies that are very close. |
| Auto Health Shot | Heals when your health is low and no enemy is near. Once on, it also works while the Walk Bot is off. |
| Auto Weapon Switch | Changes to your other gun when the magazine is empty, and goes back to the primary once no enemy is around. |
| Auto Reload | Reloads when no enemy can get a shot at you. |
| Auto Buy | Buys the items you listed at the start of a round. Each game mode can have its own list. |

### Match automation

- **Auto Accept** accepts a match when it is found.
- **Auto Rejoin** starts the game mode you chose again and joins your team.
- **Auto Disconnect** leaves after a score or time that you set.

![Automation page](docs/images/page-automation.png)

### Grenades and movement

Found under **Misc**.

- **Lineup Helper** shows where to stand and where to aim for 1,122 grenade throws on 12 maps: Ancient, Anubis, Cache,
  Dust II, Inferno, Italy, Mirage, Nuke, Office, Overpass, Train and Vertigo.
- **Lineup Aim Assist** aims the chosen throw and releases it for you. The default key is Mouse 5.
- **Trajectory Preview** draws the path of the grenade in your hand, where it bounces and where it lands.
- **Bunny Hop** jumps at the right moment while you hold a key. Jump must be set to a keyboard key in the game.

![Lineup Helper settings](docs/images/page-grenades.png)

## Overlay panels

Small panels you can leave on while you play: a status bar, active features, who is spectating you, and the bomb timer.
The status bar shows the frame rate of the game.
There is also a log that tells who you hit, where, and how much health they have left. Open the menu to drag a panel to a
new place.

![Status bar, active features, spectators and bomb timer](docs/images/overlay-panels.png)

## Using the menu

- Icons at the top open the pages. A small dot means that feature is on.
- The three dots on a row open its settings. Right-clicking the row does the same.
- **Ctrl+F** searches every setting. **Ctrl+Tab** goes to the next page, and **Ctrl+1** to **Ctrl+7** open a page directly.
- Language (English or Russian), menu size, panel opacity and the frame rate limit are in **Misc > Overlay**.
- **OBS Bypass**, on the same page, hides the overlay from screen recordings while the menu is closed.

![Overlay settings](docs/images/page-misc.png)

## Configs and files

Changes are saved automatically. On the **Configs** page you can also save a setup under a name, load it later, import one
from a friend, or choose another folder.

![Configs page](docs/images/page-configs.png)

Everything is in `Documents\PASTA`:

| Location | Contents |
| --- | --- |
| `pasta.exe` | PASTA, as installed by the loader. |
| `configs\current.cfg` | Your current settings. Edit it only while PASTA is closed. |
| `configs\hotkeys.cfg` | The menu key and the exit key. |
| `configs\*.cfg` | Your saved configs, unless you chose another folder. |
| `scripts` | Lua scripts. |
| `logs` | Logs, useful when you report a problem. |

## Lua scripts

You can add features with Lua scripts. Open **Misc > Lua API**, press **Open folder**, put the script there and press
**Refresh**.

- Scripts can read game information, draw on the overlay and add their own settings to the menu.
- They cannot open files or programs on your PC. They can press game keys only while the game is in front.
- The included **Vesta Web Radar** script shows a radar in a web browser. It is the only script allowed to use the network
  and start its own helper program.

[`docs/lua/pasta_api_test.lua`](docs/lua/pasta_api_test.lua) is an example that uses the script functions.

## Common problems

**The loader says the update check failed.** Check your internet connection. If PASTA is already installed, you can still
press Load PASTA.

**The menu does not open.** Click into the game first, then press Insert. If you changed the key, it is saved in
`Documents\PASTA\configs\hotkeys.cfg`.

**The overlay does not show over the game.** Set the game to **Fullscreen Windowed** in its video settings.

**A Walk Bot helper is greyed out.** Turn on **Enable Walk Bot** first.

**The game runs slower.** In **Misc > Overlay**, turn on FPS Limiter, lower its limit, or turn
off GPU Effects.

For anything else, use **Misc > General > Diagnostic Report** and open an
[issue](https://github.com/hypnotized1337/Cs2_Walkbot_Pasta/issues). Read the report before you share it.

## Building from source

You need Visual Studio 2022 with **Desktop development with C++**, CMake 3.25 or newer, and Git.

```powershell
cmake --preset release
cmake --build --preset release --parallel
```

This creates `pasta.exe` and `pasta_loader.exe` in `build/bin`.

| Folder | Contents |
| --- | --- |
| `src/features` | Aimbot, triggerbot, visuals, Walk Bot and grenades |
| `src/ui` | Menu and overlay |
| `src/game`, `src/simulation` | Reading the game, and bullet and map calculations |
| `src/config`, `src/scripting` | Settings and Lua |
| `loader` | The loader |
| `tools/screenshots` | Makes the pictures on this page. See [`docs/SCREENSHOTS.md`](docs/SCREENSHOTS.md) |

## Credits and license

PASTA is based on [Vesta](https://github.com/Read1dno/vesta) by Read1dno and is licensed under the Apache License 2.0. See
[`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).

The menu design is adapted from **Astral-Remake** by kdt255, through the
[hypnotized1337/Astral-Remake](https://github.com/hypnotized1337/Astral-Remake) fork. That code and its assets use the MIT
license with the Commons Clause: see [`third_party/astral/LICENSE`](third_party/astral/LICENSE) and
[`third_party/astral/THIRD_PARTY_NOTICES.md`](third_party/astral/THIRD_PARTY_NOTICES.md).

Other components and their licenses are listed in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

PASTA is not affiliated with Valve.
