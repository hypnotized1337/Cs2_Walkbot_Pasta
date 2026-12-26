# AGENTS.md

Guidance for coding agents working in this repository. Read this before building or changing behavior.

## What this is

Vesta is a Windows x64 C++23 overlay/assist for Counter-Strike 2. It attaches to the game process as an ordinary user
process (no elevation, no UIAccess) and reads game memory read-only. Dear ImGui renders the UI. The build is MSVC +
CMake with the Visual Studio generator.

## Build

CMake is not on `PATH` on this machine. Use the Visual Studio 18 CMake:

Git Bash:

```bash
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
"$CMAKE" --preset debug-local
"$CMAKE" --build --preset debug-local --target vesta -- -m
```

Existing configured tree (no reconfigure):

```bash
"$CMAKE" --build build/debug --config Debug --target vesta -- -m
```

PowerShell:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build build/debug --config Debug --target vesta -- -m
```

- Use `-m`, not `/m`, in Git Bash: MSYS rewrites `/m` to `M:/`.
- Close `pasta.exe` before linking. If the link fails with `LNK1168`, the old process still owns `build/bin/pasta.exe`.
- Output: the Debug tree writes `build/bin/pasta_debug.exe`, the optimised tree (`build/release-local`, made by `dev.sh`)
  writes `build/bin/pasta.exe`. Give the user only `pasta.exe`: Debug code is 7 to 22 times slower and costs the game
  more than half of its frame rate. Build artifacts are ignored.
- `pasta_loader` is a separate launcher target: `build/bin/pasta_loader.exe` requests administrator rights, checks the
  public GitHub release feed against `%USERPROFILE%\Documents\PASTA\version.txt`, downloads a missing or newer
  `pasta.exe` into that folder with a progress page, then opens **Load** to start Steam/CS2, wait for the game
  modules, and run the installed copy. It starts Steam and PASTA with normal rights (as children of the desktop shell)
  unless Steam or the game is elevated, checks that PASTA stays open, verifies downloads against the release asset's
  SHA-256 digest, and replaces itself when a newer loader is published (not in Debug builds). If the feed is
  unreachable, an existing Documents copy (or a legacy `pasta.exe` next to the loader) is still usable. It does not
  inject; build it with `--target pasta_loader` when needed. Private release assets cannot be downloaded anonymously,
  so the release repository must be public.
- Pushing to `main` runs `.github/workflows/release.yml`, which builds and publishes both executables as a new release.
  `.github/workflows/build.yml` builds pull requests without publishing.
- `debug-local` is the local Visual Studio 18 preset. It reuses `build/debug`. The `debug`, `release` and `profile`
  presets target Visual Studio 17 2022 for CI; do not change them to fix a local build.
- README screenshots come from `tools/screenshots/capture.ps1` (target `pasta_screenshots`, excluded from normal builds);
  see `docs/SCREENSHOTS.md`. Recapture them when a menu page or loader screen changes.
- Configure embeds `configs/legit.cfg` as the built-in default profile. If that file is absent, CMake warns and falls
  back to an empty profile. Restore the file and reconfigure to re-embed the product default.
- Debug is `/Od`; use Release or the `profile` preset for performance measurements.

## Runtime and config layout

- Live config: `%TEMP%\vesta\configs\current.cfg` (read at startup, written by the app when settings change).
- Named configs: the folder in `HKCU\Software\Vesta\ConfigFolder` (currently `C:\Users\ivan\Documents\VESTA`),
  `*.cfg`. Loading a named config copies it into the live cache; saving writes the live settings to the named file.
- Startup applies the embedded default profile, then overlays `current.cfg`. Missing or new keys inherit the
  embedded profile, which is why `configs/legit.cfg` matters.
- Loader install: `%USERPROFILE%\Documents\PASTA\pasta.exe` and `version.txt`; the loader updates it from the
  latest release at startup.
- Data root: `%TEMP%\vesta` (`configs`, `logs`, `cache`, `nav`, `walkbot`).
- Walk-bot recordings: `%TEMP%\vesta\walkbot\<map>\<t|ct>\*.route`.
- Logs/journal: `%TEMP%\vesta\logs`.
- Trace, when `VESTA_SEED_TRACE_DIR` is set: `config-at-launch.json`, `schema.json`, `scene.jsonl` in its parent.
- Edit the live cache only while `pasta.exe` is closed; the app writes it from the running process. Do not edit a
  user's named config unless the task asks for it.

## Threads and shared state

Workers are started in `src/app/runtime_session.cpp`; the loops are in `src/app/workers.cpp`:

- game state: 64 Hz; owns map/match transitions and calls `walk_bot().request_reset()`.
- movement: 1 ms active / 4 ms idle; runs auto-stop, and `walk_bot().tick()` about every 4 ms. Keep it at that: each
  tick traces walls and reads the game for every enemy.
- combat: 250 Hz; aim and ballistics.
- seed trigger; render thread (overlay); diagnostics.

Walk-bot invariants:

- `walk_bot_t::tick()` runs on the movement worker and is the only writer of its movement/route/combat state.
- `walk_bot_t::on_render()` runs on the render thread. It must not mutate movement state. It may touch only its
  render-only caches (`m_edge_visible`, `m_edge_cursor`, `m_edge_graph`).
- `m_route_mutex` guards route state shared with render: `m_graph`, `m_path`, `m_destination`,
  `m_has_destination`, `m_walking`, `m_recording_active`, `m_recordings_shown`, `m_last_origin`. Copy
  `shared_ptr`s under the lock, then release it before drawing or planning. Keep lock scopes short.
- `m_knife_watch_mutex` guards `m_knife_watch`. The movement worker writes it; the render eligibility overlay copies
  it under the lock. Every write and clear must lock it.
- `m_prediction_mutex` guards `m_prediction_view` the same way (movement worker writes, prediction overlay copies).
- `m_reset_requested` is `std::atomic<bool>`. Any thread may call `request_reset()`; only the movement worker
  consumes it, at the top of `tick()`. `match_flow` uses the same pattern.
- `m_progress` and `m_render_obstacle` are atomics for the render thread; preserve their acquire/release pairing.
- Config is immutable per snapshot. `config::publish_runtime_snapshot()` publishes a
  `shared_ptr<const runtime_snapshot>`; workers read `config::get_runtime_snapshot()` each tick. Do not read
  `config::general_settings` directly from a worker.
- Input is owned. `input_lifecycle::owned_control` sends only transitions and must be released on disable, death,
  reset or focus loss. The menu, aimbot, trigger and the player's own mouse win over walk-bot input. Never send
  input from the render thread. Gate on `render::menu_open()`, `render::combat_input_ready()`,
  `game::input_bindings().text_entry_active()` and `game_window_in_front()`.
- A feature that draws a gun asks `best_gun()` (`gun_record.hpp`) for the slot key; never hard-code slot 1 or 2. The
  record locks itself and may be read from any thread.
- `g_walk_autofire`, `g_walk_autofire_parts` and `g_walk_autofire_spray` are atomics shared with the aim/trigger
  code.

## Conventions

- C++23, MSVC x64, static CRT; Windows-only.
- Match the surrounding style: 4 spaces, Allman braces, `#pragma once`, `#include <stdafx.hpp>` first in `.cpp` files
  (never in headers), lowercase snake_case functions and types (`walk_bot_t`), `m_` members, `k_` constants,
  `[[nodiscard]]` on getters and pure functions, `const auto` locals.
- Prefer `std::scoped_lock`, `std::atomic` with explicit memory orders, `std::clamp` and `std::isfinite`.
- Comments explain why and invariants, not what. Keep them; this codebase is intentionally comment-heavy.
- Do not add third-party dependencies without asking. ImGui is pinned to a verified commit; do not bump it casually.
- Process access is external and read-only. Vesta must stay `asInvoker` (no elevation, no UIAccess). The
  `pasta_loader` is the exception: it is a separate launcher and must request administrator rights.
- Config fields: add the field in `src/config/misc.hpp` (or `combat.hpp`/`visuals.hpp`), serialize and deserialize
  it in `src/config/settings.cpp` with clamps, then add the UI row in the matching `src/ui/menu/*` page. Keep the UI
  range and the JSON clamp in sync. New fields must survive missing keys and round-trip.
- Do not commit `build/`, PDBs, logs or `.env` files. Do not edit generated files under `build/`.
- Verify with a compile, `pasta_checks` (see Recurring tasks) and, when possible, a live run. State clearly when a
  behavior was only compiled or checked, not exercised in-game.
- Work only in the repo. Do not rewrite user configs or system settings unless the task asks for it.

## Recurring tasks

`tools/dev/dev.sh` (Git Bash) runs the usual steps. Use it instead of typing the CMake lines again.

| Command | What it does |
| --- | --- |
| `tools/dev/dev.sh check` | Debug build and `pasta_checks`, then the optimised `build/bin/pasta.exe`. After every change. |
| `tools/dev/dev.sh menu [folder]` | Draws every tab of the menu and three overview sheets. Look at the sheets after a menu change. |
| `tools/dev/dev.sh images` | Redraws the README's menu images. |
| `tools/dev/dev.sh release-build` | Release build of both programs. Once before a release. |
| `tools/dev/dev.sh finish` | After the user approved a push to `main`: waits for the release, downloads it like the loader, compares checksums, brings `auto-pistol` level. |

`tools/dev/edit.py` has `edit`, `cut` and `drop_lines` for scripted edits of several files: each match must be unique and
line endings are kept.

**Remember what is going on.**

- `.github/release-notes/<next version>.md` is the list of what changed since the last release. Read it at the start of a
  session and when the user asks what is new; nobody has to remember it.
- `docs/OPEN.md` lists what is undecided or not yet tried in the game. Read it together with the notes, add to it when a
  turn ends with such a point, and remove a point once the user has settled it. It is kept apart because the loader shows
  the release notes to everybody.

**A change from start to end.**

1. Read the code that decides the behaviour before changing it, also when the user names the cause.
2. Change it, with its check, tips, Russian label and docs in the same go.
3. `dev.sh check`. For a menu change also `dev.sh menu`, and look at the sheets.
4. When `check` says `NOT UPDATED`, PASTA is running. Never kill it: ask the user to close it with End, then run it again.
5. Add a line to the release notes of the next version if the user would notice the change.
6. Say what was checked and what only the game can show. Commit, push and publish only when the user says so.

**Checks.**

- `tools/checks/main.cpp` holds the checks. Put decisions in pure code (`walk_bot_logic.hpp`) so they can be checked
  there; add a check with every new decision and config field.
- A new `.cpp` file must be listed in `CMakeLists.txt`.

**Add a setting.** All of these, or it is half done:

1. Field with its default and a comment in `src/config/misc.hpp` (or `combat.hpp`, `visuals.hpp`). New behaviour starts off.
2. Write, read and clamp in `src/config/settings.cpp`.
3. Row on the page in `src/ui/menu/`, with the same range as the clamp. Update the card's or popup's row count.
4. Tooltip: `k_walk_tips` in `walk_bot_page.cpp` plus the same line in `docs/ui_remake/walkbot_tooltips.md`, or
   `page_tips.cpp` for the other pages.
5. Russian label in `src/render/text/localization.cpp` and the tooltip's Russian text in `tooltips_ru.inc` next to it;
   `pasta_checks` lists what is missing.
6. Decide whether the walk bot presets own it (`src/config/walk_presets.hpp`: `with_preset` and `current_preset`).
7. Save and load check in `tools/checks/main.cpp`.
8. If it needs a game value, check that the value is really read: some are only read while another feature is on
   (`src/game/state/local.cpp`).

**Rows that depend on a switch.** Lock them with `locked_rows_scope` (`internal.hpp`) and a sentence that names the switch,
so a row never looks active while it does nothing. Read the feature code first: some switches need another one on a
different page (Auto Rejoin and Auto Disconnect need the walk bot).

**Add walk bot state.** Reset it in `reset_state()`, and in the new-life block of `tick()` if it must not outlive a
death. Every early `return` in `tick()` has to leave the movement keys and `g_walk_autofire` in a known state.

**Look at the menu or loader without the game.**

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/screenshots/capture.ps1 -Output <folder>
__COMPAT_LAYER=RunAsInvoker ./build/bin/pasta_loader.exe -preview idle-notes -shot out.bmp -t 0.9 -scale 1.5
./build/bin/pasta_screenshots.exe --bmp out.bmp out.png
```

Loader previews: `idle`, `idle-new`, `idle-notes`, `idle-warn`, `checking`, `downloading`, `running`, `running-modules`,
`running-long`, `success`, `failure`, `failure-long`. Leave out `-Output` to replace the README images.

**Let the user try it.** They have two copies: `Documents\PASTA\pasta.exe` is the last release (what the loader starts),
`build\bin\pasta.exe` is the local build. Say which one to run: close PASTA with End, start CS2, run
`.\build\bin\pasta.exe`. The version at the bottom of the menu does not tell them apart before a release.

**Publish.** Only when the user says so.

0. `dev.sh check` and `dev.sh release-build`.
1. Write `.github/release-notes/<next version>.md`: short plain bullets under `###` headings. The loader shows them.
   Compare it with `git diff` against the last release so nothing is missing, and go through `docs/OPEN.md` with the user.
2. Update the README and its images. Give an image a new name when it changes a lot (browsers cache by name).
3. Commit and push `main`. The workflow raises the patch version and publishes. A push of only README/docs, or a head
   commit with `[skip release]`, publishes nothing.
4. `tools/dev/dev.sh finish`.
5. Leave the `screenshot-tool` branch alone.

## Verification

- Incremental Debug build: the command above. A change to `src/stdafx.hpp` triggers a full PCH rebuild.
- If PASTA is running, the link of `pasta.exe` fails with `LNK1168`; the user has to close it first.
- For runtime issues, capture `%TEMP%\vesta\logs`, the relevant live config, and the map/scenario.
- The agent cannot see the game or overlay. Ask for a screenshot or a short clip for visual issues.
